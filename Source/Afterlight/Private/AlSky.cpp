#include "AlSky.h"

#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/PostProcessComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Curves/CurveFloat.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/KismetMaterialLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialParameterCollection.h"

namespace
{
// For trying out a mood without rebuilding: multiply what the moods say.
float GSky = 1, GSun = 1, GFog = 1, GAir = 1, GBounce = 1;
FAutoConsoleVariableRef CSky(TEXT("al.Sky"), GSky, TEXT("Sky light"));
FAutoConsoleVariableRef CSun(TEXT("al.Sun"), GSun, TEXT("Sun"));
FAutoConsoleVariableRef CFog(TEXT("al.Fog"), GFog, TEXT("Fog density"));
FAutoConsoleVariableRef CAir(TEXT("al.Air"), GAir, TEXT("Shafts of light"));
FAutoConsoleVariableRef CBounce(TEXT("al.Bounce"), GBounce, TEXT("Bounced light"));

FAlMood Mix(const FAlMood& A, const FAlMood& B, float T)
{
	if (T <= 0) return A;
	if (T >= 1) return B;
	FAlMood M;
	M.ToSun = FQuat::Slerp(FQuat::Identity, FQuat::FindBetweenVectors(A.ToSun, B.ToSun), T).RotateVector(A.ToSun);
	M.Sun = FMath::Lerp(A.Sun, B.Sun, T);
	M.SkyLight = FMath::Lerp(A.SkyLight, B.SkyLight, T);
	M.FogDensity = FMath::Lerp(A.FogDensity, B.FogDensity, T);
	M.FogGlow = FMath::Lerp(A.FogGlow, B.FogGlow, T);
	M.Air = FMath::Lerp(A.Air, B.Air, T);
	M.Storm = FMath::Lerp(A.Storm, B.Storm, T);
	M.Night = FMath::Lerp(A.Night, B.Night, T);
	M.Flare = FMath::Lerp(A.Flare, B.Flare, T);
	M.Rain = FMath::Lerp(A.Rain, B.Rain, T);
	M.Maritime = FMath::Lerp(A.Maritime, B.Maritime, T);
	M.MinGain = FMath::Lerp(A.MinGain, B.MinGain, T);
	M.Bounce = FMath::Lerp(A.Bounce, B.Bounce, T);
	M.MaxGain = FMath::Lerp(A.MaxGain, B.MaxGain, T);
	return M;
}
}

AAlSky::AAlSky()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PostUpdateWork;
	RootComponent = CreateDefaultSubobject<USceneComponent>(TEXT("Root"));

	Sun = CreateDefaultSubobject<UDirectionalLightComponent>(TEXT("Sun"));
	Sun->SetupAttachment(RootComponent);
	Sun->SetMobility(EComponentMobility::Movable);
	Sun->LightSourceAngle = .53f;
	Sun->DynamicShadowDistanceMovableLight = 20000;
	Sun->bCastVolumetricShadow = true;
	Sun->bCastCloudShadows = false;

	SkyLight = CreateDefaultSubobject<USkyLightComponent>(TEXT("SkyLight"));
	SkyLight->SetupAttachment(RootComponent);
	SkyLight->SetMobility(EComponentMobility::Movable);
	SkyLight->bRealTimeCapture = true;
	SkyLight->bLowerHemisphereIsBlack = false;

	Fog = CreateDefaultSubobject<UExponentialHeightFogComponent>(TEXT("Fog"));
	Fog->SetupAttachment(RootComponent);
	Fog->SetRelativeLocation(FVector(0, 0, -300));
	Fog->FogHeightFalloff = .02f;
	Fog->bEnableVolumetricFog = true;
	Fog->VolumetricFogScatteringDistribution = .55f;
	Fog->VolumetricFogDistance = 6000;

	Dome = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Dome"));
	Dome->SetupAttachment(RootComponent);
	Dome->SetMobility(EComponentMobility::Movable);
	Dome->SetRelativeScale3D(FVector(400));
	Dome->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Dome->SetCastShadow(false);
	Dome->SetVisibleInRayTracing(false);
	Dome->bAffectDistanceFieldLighting = false;

	Rain = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Rain"));
	Rain->SetupAttachment(RootComponent);
	Rain->SetMobility(EComponentMobility::Movable);
	Rain->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Rain->SetCastShadow(false);
	Rain->SetVisibleInRayTracing(false);
	Rain->SetVisibility(false);
	Above = CreateDefaultSubobject<USceneCaptureComponent2D>(TEXT("Above"));
	Above->SetupAttachment(RootComponent);
	Above->ProjectionType = ECameraProjectionMode::Orthographic;
	Above->CaptureSource = SCS_SceneDepth;
	Above->bCaptureEveryFrame = false;
	Above->bCaptureOnMovement = false;

	Grade = CreateDefaultSubobject<UPostProcessComponent>(TEXT("Grade"));
	Grade->SetupAttachment(RootComponent);
	Grade->bUnbound = true;

	Glass.ToSun = FVector(-.251, -.271, .929);
	Glass.Sun = FLinearColor(11.02f, 9.52f, 8.34f);
	Glass.Flare = 0;
	Glass.SkyLight = .6f;
	Glass.Bounce = 1;
	Cellar.MinGain = 6.5f;
	Well.ToSun = FVector(-.8028, .1709, .5713);
	Well.Sun = FLinearColor(2.92f, 1.743f, .878f);
	Well.FogDensity = .02f;
	Well.Flare = 0;
	Well.MaxGain = 3.2f;
	Well.SkyLight = Well.Bounce = 1;

	Plunge.ToSun = FVector(-.873, -.405, .29);
	Plunge.Flare = .5f;
	Plunge.FogDensity = .022f;
	Plunge.Air = .8f;
	Plunge.Bounce = 1;

	Storm.ToSun = FVector(.4174, -.8995, .1295);
	Storm.Sun = FLinearColor(2.82f, 1.483f, .762f);
	Storm.Flare = .5f;
	Storm.FogDensity = .026f;
	Storm.SkyLight = 4;
	Storm.Bounce = 2.5f;
	Storm.Air = .6f;
	Storm.Storm = 1;
	Storm.Rain = 1;
	Storm.Maritime = 1;

	Night.ToSun = FVector(.3131, -.9318, .1836);
	Night.Sun = FLinearColor(.30f, .455f, .655f);
	Night.Flare = 0;
	Night.FogDensity = .022f;
	Night.Air = 2.5f;
	Night.Night = 1;
	Night.SkyLight = 3;
	Night.MaxGain = 3.2f;
}

void AAlSky::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	FPostProcessSettings& S = Grade->Settings;
	// The lens material holds the picture's own tone curve, so the engine's grading stays neutral.
	S.bOverride_AutoExposureMethod = true;
	S.AutoExposureMethod = AEM_Histogram;
	S.bOverride_AutoExposureMinBrightness = S.bOverride_AutoExposureMaxBrightness = true;
	S.AutoExposureMinBrightness = .006f; // luminances
	S.AutoExposureMaxBrightness = 64;
	S.bOverride_AutoExposureLowPercent = S.bOverride_AutoExposureHighPercent = true;
	S.AutoExposureLowPercent = 20;
	S.AutoExposureHighPercent = 90;
	S.bOverride_AutoExposureSpeedUp = S.bOverride_AutoExposureSpeedDown = true;
	S.AutoExposureSpeedUp = 5.2f;
	S.AutoExposureSpeedDown = 2.3f;
	S.bOverride_AutoExposureBias = true;
	S.bOverride_AutoExposureBiasCurve = true;
	S.AutoExposureBiasCurve = Iris;
	S.bOverride_BloomIntensity = S.bOverride_BloomThreshold = true;
	S.BloomIntensity = .5f;
	S.BloomThreshold = -1;
	S.bOverride_VignetteIntensity = true;
	S.VignetteIntensity = 0;
	S.bOverride_MotionBlurAmount = true;
	S.MotionBlurAmount = .25f;
	S.bOverride_LumenSceneLightingQuality = S.bOverride_LumenFinalGatherQuality = true;
	S.LumenSceneLightingQuality = 1.5f;
	S.LumenFinalGatherQuality = 1.5f;
	S.bOverride_LumenMaxTraceDistance = true;
	S.LumenMaxTraceDistance = 15000;
	S.bOverride_LocalExposureHighlightContrastScale = S.bOverride_LocalExposureShadowContrastScale = true;
	S.LocalExposureHighlightContrastScale = S.LocalExposureShadowContrastScale = 1;
	S.WeightedBlendables.Array.Reset();
	LensNow = Lens ? UMaterialInstanceDynamic::Create(Lens, this) : nullptr;
	if (LensNow) S.WeightedBlendables.Array.Add(FWeightedBlendable(1, LensNow));
	DomeNow = Dome->GetStaticMesh() && Dome->GetMaterial(0) ? Dome->CreateDynamicMaterialInstance(0, Cast<UMaterialInstanceDynamic>(Dome->GetMaterial(0)) ? Cast<UMaterialInstanceDynamic>(Dome->GetMaterial(0))->Parent.Get() : Dome->GetMaterial(0)) : nullptr;
	if (Depths) S.WeightedBlendables.Array.Add(FWeightedBlendable(1, Depths));
	Apply(Evening);
}

/** The rain goes with the viewer; the roofs are looked at from above when the storm hall comes into view. */
void AAlSky::Pour(const FVector& Eye, float Seconds)
{
	const bool bPours = Current.Rain > .02f;
	Rain->SetVisibility(bPours && RainNow);
	if (!bPours || !RainNow)
	{
		RoofAge = 0;
		return;
	}
	Rain->SetWorldLocation(Eye);
	RainNow->SetScalarParameterValue(TEXT("Amount"), Current.Rain);
	RainNow->SetScalarParameterValue(TEXT("Flash"), Flash);
	// Twice: what was still streaming in at first is there the second time.
	const float Was = RoofAge;
	RoofAge += Seconds;
	if ((Was <= .1f && RoofAge > .1f) || (Was <= 3 && RoofAge > 3)) Above->CaptureScene();
}

void AAlSky::BeginPlay()
{
	Super::BeginPlay();
	OnConstruction(GetActorTransform()); // a packaged level does not run this by itself, and the sky would stay at evening
	// 84 metres square over Les Marees, seen from 60 metres up: how far a drop falls before it lands. The falling rain
	// stops there, and the ground (M_Worn's RainTop and RainArea) is wet only where the sky is open above it.
	constexpr float Wide = 8400;
	const FVector Over(2900, -18800, 6000);
	Roofs = LoadObject<UTextureRenderTarget2D>(nullptr, TEXT("/Game/Afterlight/World/RT_RainTop.RT_RainTop"));
	Above->SetWorldLocationAndRotation(Over, FRotationMatrix::MakeFromXZ(FVector(0, 0, -1), FVector(0, -1, 0)).ToQuat());
	Above->OrthoWidth = Wide;
	Above->TextureTarget = Roofs;
	if (Rain->GetStaticMesh()) RainNow = Rain->CreateDynamicMaterialInstance(0);
	if (RainNow)
	{
		RainNow->SetTextureParameterValue(TEXT("Roofs"), Roofs);
		RainNow->SetVectorParameterValue(TEXT("Roof"), FLinearColor(Over.X - Wide / 2, Over.Y - Wide / 2, Wide, Over.Z));
	}
	NextStrike = FMath::FRandRange(6.f, 16.f);
}

/** The Iris hall: x 7.7 to 33.3 m, z -57.2 to -31.7 m. */
static bool InGlass(const FVector& P) { return P.X > 772 && P.X < 3328 && P.Y > -5723 && P.Y < -3174; }

FAlMood AAlSky::At(const FVector& Where) const
{
	// Along the walk (y, centimetres): the old baths to -164 m, the wave hall to -226 m, then the night.
	const float Sea = FMath::SmoothStep(16400.f, 17100.f, float(-Where.Y)), Dark = FMath::SmoothStep(22500.f, 23000.f, float(-Where.Y));
	if (InGlass(Where)) return Glass;
	const FAlMood Deep = Mix(Well, Plunge, FMath::SmoothStep(0.f, 90.f, float(Where.Z)));
	const FAlMood Old = Mix(Evening, Cellar, FMath::SmoothStep(2150.f, 2450.f, float(-Where.Y)) * (1 - FMath::SmoothStep(3050.f, 3300.f, float(-Where.Y))));
	return Mix(Mix(Mix(Old, Deep, FMath::SmoothStep(9650.f, 9950.f, float(-Where.Y))), Storm, Sea), Night, Dark);
}

void AAlSky::Dye(bool bGlass)
{
	if (bGlass == bDyed) return;
	bDyed = bGlass;
	Sun->SetLightFunctionMaterial(bGlass ? Pane.Get() : nullptr);
	if (!bGlass) return;
	// The tile is centred on the pane (Shaders/Main/Pane.ush).
	constexpr double Tile = 2600;
	Sun->SetLightFunctionScale(FVector(Tile));
	Sun->LightFunctionFadeDistance = 20000;
	const FRotationMatrix Axes((-Glass.ToSun).Rotation());
	Sun->SetWorldLocation(FVector(2050, -4450, 1136) - (Axes.GetScaledAxis(EAxis::Y) + Axes.GetScaledAxis(EAxis::Z)) * Tile * .5);
}

void AAlSky::Apply(const FAlMood& Mood)
{
	Current = Mood;
	Sun->SetWorldRotation((-Mood.ToSun).Rotation());
	const float Lux = FMath::Max(.001f, Mood.Sun.GetMax());
	Sun->SetLightColor(Mood.Sun / Lux);
	Sun->SetIntensity(Lux * GSun);
	Sun->SetVolumetricScatteringIntensity(Mood.Air * GAir);
	SkyLight->SetIntensity(Mood.SkyLight * GSky);
	Fog->SetFogDensity(Mood.FogDensity * GFog);
	Fog->SetVolumetricFogExtinctionScale(Mood.Air);
	if (Dome->GetStaticMesh()) Fog->SetFogCutoffDistance(Dome->Bounds.SphereRadius * .4f); // the sky paints its own haze
	Fog->SetVolumetricFogEmissive(Mood.FogGlow + FLinearColor(.5f, .6f, .8f) * Flash * .02f);
	if (DomeNow)
	{
		DomeNow->SetScalarParameterValue(TEXT("Storm"), Mood.Storm);
		DomeNow->SetScalarParameterValue(TEXT("Night"), Mood.Night);
		DomeNow->SetScalarParameterValue(TEXT("Flash"), Flash * FMath::Square(FMath::Abs(FMath::Sin(Flash * 11.f))));
	}

	FPostProcessSettings& S = Grade->Settings;
	S.AutoExposureBias = Exposure;
	S.bOverride_LumenDiffuseColorBoost = true;
	S.LumenDiffuseColorBoost = Mood.Bounce * GBounce;
	if (LensNow)
	{
		LensNow->SetScalarParameterValue(TEXT("Maritime"), Mood.Maritime);
		LensNow->SetScalarParameterValue(TEXT("Sunny"), Mood.Flare);
		LensNow->SetScalarParameterValue(TEXT("Least"), Mood.MinGain);
		LensNow->SetScalarParameterValue(TEXT("Widest"), Mood.MaxGain);
		LensNow->SetScalarParameterValue(TEXT("Body"), Bodycam);
		LensNow->SetScalarParameterValue(TEXT("Sharp"), Sharpness);
		LensNow->SetVectorParameterValue(TEXT("ToSun"), FLinearColor(Mood.ToSun));
	}
	if (World && GetWorld() && GetWorld()->IsGameWorld())
	{
		UKismetMaterialLibrary::SetScalarParameterValue(this, World, TEXT("Rain"), Mood.Rain);
	}
}

void AAlSky::Tick(float Seconds)
{
	Super::Tick(Seconds);
	const UWorld* W = GetWorld();
	FVector Eye = GetActorLocation();
	if (W->IsGameWorld())
	{
		if (const APlayerController* Player = W->GetFirstPlayerController())
		{
			FRotator Unused;
			Player->GetPlayerViewPoint(Eye, Unused);
		}
	}
	else if (W->ViewLocationsRenderedLastFrame.Num()) Eye = W->ViewLocationsRenderedLastFrame[0];
	else return;
	FAlMood Mood = At(Eye);
	if (W->IsGameWorld() && Mood.Rain > .5f)
	{
		NextStrike -= Seconds;
		if (NextStrike < 0)
		{
			Flash = 1;
			NextStrike = FMath::FRandRange(11.f, 34.f);
			OnStrike.Broadcast(FMath::FRandRange(400.f, 2600.f));
		}
	}
	Flash = FMath::Max(0.f, Flash - Seconds * 2.2f);
	Dye(InGlass(Eye));
	Apply(Mood);
	if (W->IsGameWorld()) Pour(Eye, Seconds);
}
