#include "AlPlay.h"
#include "AlMover.h"
#include "AlVisitor.h"

#include "AudioMixerBlueprintLibrary.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/App.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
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
	else if (W[0] == TEXT("movers"))
		for (TActorIterator<AAlMover> It(GetWorld()); It; ++It)
			UE_LOG(LogTemp, Display, TEXT("AlPlay: mover %s kind %d at %s visible %d size %.0f"), *It->GetName(), int32(It->Kind), *(It->Body->GetComponentLocation() / 100).ToCompactString(), It->Body->IsVisible(), It->Body->Bounds.SphereRadius);
}
