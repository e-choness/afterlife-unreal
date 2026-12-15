#include "AlSky.h"

#include "Components/DirectionalLightComponent.h"
#include "Components/ExponentialHeightFogComponent.h"
#include "Components/PostProcessComponent.h"
#include "Components/SkyAtmosphereComponent.h"
#include "Components/SkyLightComponent.h"
#include "Components/VolumetricCloudComponent.h"
#include "Curves/CurveFloat.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/KismetMaterialLibrary.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialParameterCollection.h"

namespace
{
FAlMood Mix(const FAlMood& A, const FAlMood& B, float T)
{
	if (T <= 0) return A;
	if (T >= 1) return B;
	FAlMood M;
	M.ToSun = FQuat::Slerp(FQuat::Identity, FQuat::FindBetweenVectors(A.ToSun, B.ToSun), T).RotateVector(A.ToSun);
	M.Sun = FMath::Lerp(A.Sun, B.Sun, T);
	M.SkyTint = FMath::Lerp(A.SkyTint, B.SkyTint, T);
	M.SkyLight = FMath::Lerp(A.SkyLight, B.SkyLight, T);
	M.FogDensity = FMath::Lerp(A.FogDensity, B.FogDensity, T);
	M.FogGlow = FMath::Lerp(A.FogGlow, B.FogGlow, T);
	M.Air = FMath::Lerp(A.Air, B.Air, T);
	M.Clouds = FMath::Lerp(A.Clouds, B.Clouds, T);
	M.Rain = FMath::Lerp(A.Rain, B.Rain, T);
	M.Maritime = FMath::Lerp(A.Maritime, B.Maritime, T);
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
	Sun->bAtmosphereSunLight = true;
	Sun->LightSourceAngle = .53f;
	Sun->DynamicShadowDistanceMovableLight = 20000;
	Sun->bCastVolumetricShadow = true;
	Sun->bCastCloudShadows = false;

	Atmosphere = CreateDefaultSubobject<USkyAtmosphereComponent>(TEXT("Atmosphere"));
	Atmosphere->SetupAttachment(RootComponent);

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

	Clouds = CreateDefaultSubobject<UVolumetricCloudComponent>(TEXT("Clouds"));
	Clouds->SetupAttachment(RootComponent);
	Clouds->LayerBottomAltitude = 1.4f;
	Clouds->LayerHeight = 4;

	Grade = CreateDefaultSubobject<UPostProcessComponent>(TEXT("Grade"));
	Grade->SetupAttachment(RootComponent);
	Grade->bUnbound = true;

	Glass.ToSun = FVector(-.251, -.271, .929);
	Glass.Sun = FLinearColor(11.02f, 9.52f, 8.34f);
	Glass.SkyLight = Evening.SkyLight;
	Well.ToSun = FVector(-.8028, .1709, .5713);
	Well.Sun = FLinearColor(2.92f, 1.743f, .878f);
	Well.FogDensity = .02f;

	Storm.ToSun = FVector(.4174, -.8995, .1295);
	Storm.Sun = FLinearColor(2.82f, 1.483f, .762f);
	Storm.SkyTint = FLinearColor(.52f, .66f, 1.f);
	Storm.SkyLight = .9f;
	Storm.FogDensity = .03f;
	Storm.Air = .6f;
	Storm.Clouds = 1;
	Storm.Rain = 1;
	Storm.Maritime = 1;

	Night.ToSun = FVector(.3131, -.9318, .1836);
	Night.Sun = FLinearColor(.30f, .455f, .655f);
	Night.SkyTint = FLinearColor(.35f, .6f, 1.f);
	Night.SkyLight = 1.2f;
	Night.FogDensity = .03f;
	Night.Air = 2;
	Night.Clouds = .35f;
	Night.MaxGain = 2.38f;
}

void AAlSky::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	FPostProcessSettings& S = Grade->Settings;
	// The lens material holds the picture's own tone curve, so the engine's grading stays neutral.
	S.bOverride_AutoExposureMethod = true;
	S.AutoExposureMethod = AEM_Histogram;
	S.bOverride_AutoExposureMinBrightness = S.bOverride_AutoExposureMaxBrightness = true;
	S.AutoExposureMinBrightness = -8;
	S.AutoExposureMaxBrightness = 8;
	S.bOverride_AutoExposureLowPercent = S.bOverride_AutoExposureHighPercent = true;
	S.AutoExposureLowPercent = 20;
	S.AutoExposureHighPercent = 96;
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
	if (Depths) S.WeightedBlendables.Array.Add(FWeightedBlendable(1, Depths));
	Apply(Evening);
}

void AAlSky::BeginPlay()
{
	Super::BeginPlay();
	NextStrike = FMath::FRandRange(6.f, 16.f);
}

/** The Iris hall: x 7.7 to 33.3 m, z -57.2 to -31.7 m. */
static bool InGlass(const FVector& P) { return P.X > 772 && P.X < 3328 && P.Y > -5723 && P.Y < -3174; }

FAlMood AAlSky::At(const FVector& Where) const
{
	// Along the walk (y, centimetres): the old baths to -164 m, the wave hall to -226 m, then the night.
	const float Sea = FMath::SmoothStep(16400.f, 17100.f, float(-Where.Y)), Dark = FMath::SmoothStep(22500.f, 23000.f, float(-Where.Y));
	if (InGlass(Where)) return Glass;
	return Mix(Mix(Mix(Evening, Well, FMath::SmoothStep(9650.f, 9950.f, float(-Where.Y))), Storm, Sea), Night, Dark);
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
	// The atmosphere dims and reddens what it lets through; ask for what is left to be the light we want.
	FLinearColor Through = Atmosphere->GetAtmosphereTransmitanceOnGroundAtPlanetTop(Sun);
	const FLinearColor Outer(Mood.Sun.R / FMath::Max(.05f, Through.R), Mood.Sun.G / FMath::Max(.05f, Through.G), Mood.Sun.B / FMath::Max(.05f, Through.B));
	const float Lux = FMath::Max(.001f, Outer.GetMax());
	Sun->SetLightColor(Outer / Lux, false);
	Sun->SetIntensity(Lux);
	Sun->SetVolumetricScatteringIntensity(Mood.Air);
	// The sky should not take the sun's warm correction with it.
	const FLinearColor Cool(Mood.SkyTint.R * Lux / FMath::Max(.01f, Outer.R), Mood.SkyTint.G * Lux / FMath::Max(.01f, Outer.G), Mood.SkyTint.B * Lux / FMath::Max(.01f, Outer.B));
	Atmosphere->SetSkyLuminanceFactor(Cool / FMath::Max(1.f, Cool.GetMax()));
	SkyLight->SetIntensity(Mood.SkyLight);
	Fog->SetFogDensity(Mood.FogDensity);
	Fog->SetVolumetricFogExtinctionScale(Mood.Air);
	Fog->SetVolumetricFogEmissive(Mood.FogGlow + FLinearColor(.5f, .6f, .8f) * Flash * .02f);
	Clouds->SetVisibility(Mood.Clouds > .02f);

	FPostProcessSettings& S = Grade->Settings;
	S.AutoExposureBias = Exposure;
	// The gain stays below MaxGain: no metering of anything darker than that answers to.
	S.AutoExposureMinBrightness = FMath::Log2(.18f / FMath::Max(.1f, Mood.MaxGain)) + 3 - 1.5f;
	if (LensNow)
	{
		LensNow->SetScalarParameterValue(TEXT("Maritime"), Mood.Maritime);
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
	if (Flash > 0)
	{
		// Two or three quick pulses out of the cloud.
		const float Pulse = Flash * FMath::Square(FMath::Abs(FMath::Sin(Flash * 11.f)));
		Mood.SkyLight *= 1 + 9 * Pulse * Mood.Rain;
	}
	Dye(InGlass(Eye));
	Apply(Mood);
}
