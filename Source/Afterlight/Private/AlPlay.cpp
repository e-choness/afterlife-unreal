#include "AlPlay.h"
#include "AlMover.h"
#include "AlPool.h"
#include "AlScreen.h"
#include "AlWaves.h"
#include "Camera/PlayerCameraManager.h"
#include "Framework/Application/SlateApplication.h"
#include "AlUse.h"
#include "AlVisitor.h"

#include "AudioMixerBlueprintLibrary.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "RHI.h"
#include "UnrealClient.h"

bool UAlPlay::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	FString Unused;
	return World && World->IsGameWorld() && FParse::Value(FCommandLine::Get(), TEXT("alplay="), Unused);
}

void UAlPlay::OnWorldBeginPlay(UWorld& World)
{
	Super::OnWorldBeginPlay(World);
	FString List;
	FParse::Value(FCommandLine::Get(), TEXT("alplay="), List, false);
	List.ParseIntoArray(Lines, TEXT("|"));
}

void UAlPlay::Press(const FKey& Key, bool bDown)
{
	APlayerController* Player = GetWorld()->GetFirstPlayerController();
	FInputKeyEventArgs Args = FInputKeyEventArgs::CreateSimulated(Key, bDown ? IE_Pressed : IE_Released, bDown ? 1.f : 0.f);
	Player->InputKey(Args);
}

void UAlPlay::Tick(float Seconds)
{
	Super::Tick(Seconds);
	APlayerController* Player = GetWorld()->GetFirstPlayerController();
	if (!Player) return;
	if (Tapped.IsValid()) { Press(Tapped, false); Tapped = FKey(); }
	if (Frames > 0)
	{
		// One picture of every frame: what flickers shows between one and the next.
		FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Play") / FString::Printf(TEXT("%s_%03d.png"), *Film, Frame++)), true, false);
		if (const AAlVisitor* V = Cast<AAlVisitor>(Player->GetPawn()))
		{
			FVector Eye;
			FRotator Unused;
			Player->GetPlayerViewPoint(Eye, Unused);
			const FVector P = V->GetActorLocation();
			FString Hands;
			if (const USkeletalMeshComponent* Skin = V->Figure())
				for (const TCHAR* Hand : { TEXT("hand_l"), TEXT("hand_r") })
				{
					const FVector H = Unused.UnrotateVector(Skin->GetBoneLocation(Hand) - Eye);
					Hands += FString::Printf(TEXT(" %s %.0f %.0f %.0f"), Hand, H.X, H.Y, H.Z);
				}
			UE_LOG(LogTemp, Display, TEXT("AlFilm: %s %d eye %.1f %.1f %.1f body %.1f mode %d swims %d step %.4f%s"), *Film, Frame - 1, Eye.X, Eye.Y, Eye.Z, P.Z, int32(V->GetCharacterMovement()->MovementMode), V->IsSwimming(), Seconds, *Hands);
		}
		--Frames;
		return;
	}
	if (CostLeft > 0)
	{
		GpuSum += FPlatformTime::ToMilliseconds(RHIGetGPUFrameCycles(0));
		FrameSum += FApp::GetDeltaTime() * 1000;
		++CostFrames;
		if ((CostLeft -= FApp::GetDeltaTime()) <= 0)
			UE_LOG(LogTemp, Display, TEXT("AlCost: %s gpu %.2f ms frame %.2f ms over %d frames"), *Costed, GpuSum / CostFrames, FrameSum / CostFrames, CostFrames);
		return;
	}
	Left -= FMath::Min(float(FApp::GetDeltaTime()), .1f); // the menu stops the world, not this
	if (Left > 0) return;
	if (!Lines.IsValidIndex(At))
	{
		UKismetSystemLibrary::QuitGame(this, nullptr, EQuitPreference::Quit, true);
		return;
	}
	TArray<FString> W;
	Lines[At++].ParseIntoArray(W, TEXT(";"));
	auto Number = [&](int32 I) { return W.IsValidIndex(I) ? FCString::Atof(*W[I]) : 0.f; };
	AAlVisitor* V = Cast<AAlVisitor>(Player->GetPawn());
	if (W[0] == TEXT("hold") || W[0] == TEXT("let")) Press(FKey(*W[1]), W[0] == TEXT("hold"));
	else if (W[0] == TEXT("tap")) { Tapped = FKey(*W[1]); Press(Tapped, true); Left = .05f; }
	else if (W[0] == TEXT("wait")) Left = Number(1);
	else if (W[0] == TEXT("cmd")) Player->ConsoleCommand(W[1].Replace(TEXT("+"), TEXT(" "))); // a command line has no spaces
	else if (W[0] == TEXT("look")) Player->SetControlRotation(FRotator(Number(2), FMath::RadiansToDegrees(FMath::Atan2(-FMath::Cos(FMath::DegreesToRadians(Number(1))), -FMath::Sin(FMath::DegreesToRadians(Number(1))))), 0));
	else if (W[0] == TEXT("go") && V) V->GoTo(*W[1]);
	else if (W[0] == TEXT("at") && V) V->SetActorLocation(FVector(Number(1), Number(3), Number(2)) * 100 + FVector(0, 0, 92));
	else if (W[0] == TEXT("shot"))
	{
		FScreenshotRequest::RequestScreenshot(FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Play") / W[1] + TEXT(".png")), true, false);
		Left = .3f;
	}
	else if (W[0] == TEXT("film")) { Film = W[1]; Frame = 0; Frames = int32(Number(2)); }
	else if (W[0] == TEXT("still") && V) V->Motion = 0;
	else if (W[0] == TEXT("cost")) { Costed = W[1]; CostLeft = Number(2); GpuSum = FrameSum = 0; CostFrames = 0; }
	else if (W[0] == TEXT("say") && V)
	{
		const FVector P = V->GetActorLocation() / 100, S = V->GetVelocity() / 100;
		UE_LOG(LogTemp, Display, TEXT("AlPlay: at %.2f %.2f %.2f, speed %.2f (up %.2f), mode %d, swims %d, under %d, offered \"%s\""), P.X, P.Z, P.Y, S.Size2D(), S.Z, int32(V->GetCharacterMovement()->MovementMode), V->IsSwimming(), V->IsUnderwater(), *V->Offer().ToString());
	}
	else if (W[0] == TEXT("hear")) UAudioMixerBlueprintLibrary::StartRecordingOutput(this, 60);
	else if (W[0] == TEXT("heard"))
	{
		UAudioMixerBlueprintLibrary::StopRecordingOutput(this, EAudioRecordingExportType::WavFile, W[1], TEXT("")); // Saved/BouncedWavFiles
		Left = 1;
	}
	else if (W[0] == TEXT("poke"))
	{
		// Something falls on the water at a place on the web build's plan (x, z), this hard.
		// "poke;ahead;1" drops it where the eye looks.
		const bool bAhead = W.IsValidIndex(1) && W[1] == TEXT("ahead");
		const FVector Eye = Player->PlayerCameraManager->GetCameraLocation(), Way = Player->PlayerCameraManager->GetCameraRotation().Vector();
		for (TActorIterator<AAlPool> It(GetWorld()); It; ++It)
		{
			const FVector Spot = bAhead && Way.Z < -.05 ? Eye + Way * ((It->Top - Eye.Z) / Way.Z) : FVector(Number(1) * 100, Number(2) * 100, 0);
			if (It->Plan.IsInside(FVector2D(Spot)))
			{
				It->Disturb(FVector(Spot.X, Spot.Y, It->Top), Number(bAhead ? 2 : 3));
				UE_LOG(LogTemp, Display, TEXT("AlPoke: %s at %.2f %.2f"), *It->GetActorNameOrLabel(), Spot.X / 100, Spot.Y / 100);
			}
		}
	}
	else if (W[0] == TEXT("waves"))
	{
		if (const UAlWaves* Waves = GetWorld()->GetSubsystem<UAlWaves>()) UE_LOG(LogTemp, Display, TEXT("AlWaves: %s"), *Waves->Describe());
	}
	else if (W[0] == TEXT("title")) { if (AAlScreen* S = Cast<AAlScreen>(Player->GetHUD())) S->ShowTitle(); }
	else if (W[0] == TEXT("key"))
	{
		// A key as the menus hear it, through Slate.
		const FKeyEvent Event(FKey(*W[1]), FModifierKeysState(), 0, false, 0, 0);
		FSlateApplication::Get().ProcessKeyDownEvent(Event);
		FSlateApplication::Get().ProcessKeyUpEvent(Event);
		Left = .25f;
	}
	else if (W[0] == TEXT("probe"))
	{
		// What lies under a point of the screen (fractions of its width and height), in the web version's metres.
		int32 Wide = 0, High = 0;
		Player->GetViewportSize(Wide, High);
		FVector From, Way;
		if (Player->DeprojectScreenPositionToWorld(Number(2) * Wide, Number(3) * High, From, Way))
		{
			FHitResult Hit;
			FCollisionQueryParams Q(NAME_None, true, Player->GetPawn());
			if (GetWorld()->LineTraceSingleByChannel(Hit, From, From + Way * 5000, ECC_Visibility, Q))
			{
				const FVector P = Hit.ImpactPoint / 100, N = Hit.ImpactNormal;
				UE_LOG(LogTemp, Display, TEXT("AlPlay: probe %s at %.2f %.2f %.2f normal %.2f %.2f %.2f on %s"), *W[1], P.X, P.Z, P.Y, N.X, N.Z, N.Y, Hit.GetActor() ? *Hit.GetActor()->GetActorNameOrLabel() : TEXT("-"));
			}
			else UE_LOG(LogTemp, Display, TEXT("AlPlay: probe %s nothing"), *W[1]);
		}
	}
	else if (W[0] == TEXT("near") && V)
	{
		// What a hand could use within so many metres, and in a hall that is shown.
		TMap<FString, int32> Found;
		for (TActorIterator<AActor> It(GetWorld()); It; ++It)
		{
			const AAlMover* M = Cast<AAlMover>(*It);
			const AAlUse* U = Cast<AAlUse>(*It);
			if ((!U && !(M && (M->Kind == EAlMover::Toy || M->Kind == EAlMover::Curtain))) || It->IsHidden()) continue;
			if (FVector::Dist(It->GetActorLocation(), V->GetActorLocation()) > Number(1) * 100) continue;
			++Found.FindOrAdd(U ? StaticEnum<EAlUse>()->GetNameStringByValue(int64(U->Kind)) : M->Kind == EAlMover::Toy ? TEXT("toy") : TEXT("curtain"));
		}
		FString List;
		for (const auto& [Name, Count] : Found) List += FString::Printf(TEXT(" %s×%d"), *Name, Count);
		UE_LOG(LogTemp, Display, TEXT("AlPlay: near %s:%s"), *V->GetActorLocation().ToCompactString(), *List);
	}
	else if (W[0] == TEXT("movers"))
		for (TActorIterator<AAlMover> It(GetWorld()); It; ++It)
			UE_LOG(LogTemp, Display, TEXT("AlPlay: mover %s kind %d at %s visible %d size %.0f"), *It->GetName(), int32(It->Kind), *(It->Body->GetComponentLocation() / 100).ToCompactString(), It->Body->IsVisible(), It->Body->Bounds.SphereRadius);
}
