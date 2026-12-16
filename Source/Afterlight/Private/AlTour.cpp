#include "AlTour.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/PlayerStart.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "SceneManagement.h"
#include "SceneView.h"
#include "SceneViewExtension.h"
#include "UnrealClient.h"

namespace
{
float GGain = 0, GScene = 0;
/** Reads how far the lens has opened, to set beside the web version's. */
class FAlMeter : public FSceneViewExtensionBase
{
public:
	FAlMeter(const FAutoRegister& R) : FSceneViewExtensionBase(R) {}
	virtual void SetupViewFamily(FSceneViewFamily&) override {}
	virtual void BeginRenderViewFamily(FSceneViewFamily&) override {}
	virtual void SetupView(FSceneViewFamily&, FSceneView& View) override
	{
		if (!View.State) return;
		GGain = View.State->GetLastEyeAdaptationExposure();
		GScene = View.State->GetLastAverageSceneLuminance();
	}
};
TSharedPtr<FAlMeter, ESPMode::ThreadSafe> Meter;
}

bool UAlTour::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	FString Unused;
	return World && World->IsGameWorld() && FParse::Value(FCommandLine::Get(), TEXT("altour="), Unused);
}

void UAlTour::OnWorldBeginPlay(UWorld& World)
{
	Super::OnWorldBeginPlay(World);
	Meter = FSceneViewExtensions::NewExtension<FAlMeter>();
	FString List;
	FParse::Value(FCommandLine::Get(), TEXT("altour="), List, false);
	FParse::Value(FCommandLine::Get(), TEXT("alwait="), Wait);
	TArray<FString> Names;
	List.ParseIntoArray(Names, TEXT(","));
	for (TActorIterator<APlayerStart> It(&World); It; ++It)
		if (It->PlayerStartTag != NAME_None && (List == TEXT("all") || Names.Contains(It->PlayerStartTag.ToString()))) Stops.Add(It->PlayerStartTag);
	Eye = World.SpawnActor<ACameraActor>();
	Eye->GetCameraComponent()->bConstrainAspectRatio = false;
	// 74 degrees from top to bottom, as in the web version.
	Eye->GetCameraComponent()->SetFieldOfView(FMath::RadiansToDegrees(2 * FMath::Atan(FMath::Tan(FMath::DegreesToRadians(37.)) * 16 / 9)));
	Next();
	Left += 4; // the first picture also waits for what is still loading
}

void UAlTour::Next()
{
	++Index;
	bShot = false;
	Left = Wait;
	if (!Stops.IsValidIndex(Index))
	{
		Meter.Reset();
		UKismetSystemLibrary::QuitGame(this, nullptr, EQuitPreference::Quit, true);
		return;
	}
	for (TActorIterator<APlayerStart> It(GetWorld()); It; ++It)
		if (It->PlayerStartTag == Stops[Index]) Eye->SetActorLocationAndRotation(It->GetActorLocation(), It->GetActorRotation());
}

void UAlTour::Tick(float Seconds)
{
	Super::Tick(Seconds);
	if (!Stops.IsValidIndex(Index)) return;
	if (APlayerController* Player = GetWorld()->GetFirstPlayerController()) if (Player->GetViewTarget() != Eye) Player->SetViewTarget(Eye);
	Left -= FMath::Min(Seconds, .1f);
	if (Left > 0) return;
	if (!bShot)
	{
		const FString File = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Tour") / Stops[Index].ToString() + TEXT(".png"));
		FScreenshotRequest::RequestScreenshot(File, false, false);
		UE_LOG(LogTemp, Display, TEXT("AlTour: %s, gain %.3f, scene %.4f"), *File, GGain, GScene);
		bShot = true;
		Left = .6f;
		// Console commands for a look behind the picture: -alexec=ShowFlag.Lighting:0|r.Fog:0
		FString Commands;
		if (FParse::Value(FCommandLine::Get(), TEXT("alexec="), Commands, false))
		{
			TArray<FString> Lines;
			Commands.Replace(TEXT(":"), TEXT(" ")).ParseIntoArray(Lines, TEXT("|"));
			for (const FString& Line : Lines) GEngine->Exec(GetWorld(), *Line);
		}
	}
	else Next();
}
