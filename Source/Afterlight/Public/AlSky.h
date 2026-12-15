#pragma once

#include "GameFramework/Actor.h"
#include "AlSky.generated.h"

class UDirectionalLightComponent;
class UExponentialHeightFogComponent;
class UMaterialInstanceDynamic;
class UMaterialInterface;
class UMaterialParameterCollection;
class UPostProcessComponent;
class USkyAtmosphereComponent;
class USkyLightComponent;
class UVolumetricCloudComponent;
class UCurveFloat;

/** The light and weather of one part of the baths. Light is given as it arrives on the ground. */
USTRUCT(BlueprintType)
struct AFTERLIGHT_API FAlMood
{
	GENERATED_BODY()

	/** Direction towards the sun or the moon. */
	UPROPERTY(EditAnywhere) FVector ToSun = FVector(-.8686, -.4029, .2885);
	/** What the sun gives a surface that faces it, red, green and blue. */
	UPROPERTY(EditAnywhere) FLinearColor Sun = FLinearColor(15.8f, 8.29f, 3.48f);
	UPROPERTY(EditAnywhere) FLinearColor SkyTint = FLinearColor::White;
	UPROPERTY(EditAnywhere) float SkyLight = 1;
	UPROPERTY(EditAnywhere) float FogDensity = .012f;
	UPROPERTY(EditAnywhere) FLinearColor FogGlow = FLinearColor::Black;
	/** How thick the air is for shafts of light. */
	UPROPERTY(EditAnywhere) float Air = 1;
	UPROPERTY(EditAnywhere) float Clouds = 0;
	UPROPERTY(EditAnywhere) float Rain = 0;
	/** The lens of the seaside chapter: a washed, warmer picture. */
	UPROPERTY(EditAnywhere) float Maritime = 0;
	/** The widest the lens opens, as a gain: at night it stays half shut so that neon keeps its darkness. */
	UPROPERTY(EditAnywhere) float MaxGain = 7.8f;
};

/**
 * Sun, sky, fog, clouds, rain and the lens. Blends between the golden evening of the old baths, the storm over
 * Les Marées and the night of La Nocturne as the viewer walks from one to the next.
 */
UCLASS()
class AFTERLIGHT_API AAlSky : public AActor
{
	GENERATED_BODY()

public:
	AAlSky();
	virtual void OnConstruction(const FTransform& Transform) override;
	virtual void BeginPlay() override;
	virtual void Tick(float Seconds) override;
	virtual bool ShouldTickIfViewportsOnly() const override { return true; }

	/** The mood at a place, blended over the doorways between areas. */
	FAlMood At(const FVector& Where) const;
	const FAlMood& Now() const { return Current; }
	/** Lightning has struck: the thunder follows after the distance. */
	DECLARE_MULTICAST_DELEGATE_OneParam(FOnStrike, float /*Distance in metres*/);
	FOnStrike OnStrike;

	UPROPERTY(EditAnywhere, Category = "Afterlight") FAlMood Evening;
	/** Under the glass ceiling, whose prisms turn the sun into a well of coloured light. */
	UPROPERTY(EditAnywhere, Category = "Afterlight") FAlMood Glass;
	/** The cinema and the hall over its tank. */
	UPROPERTY(EditAnywhere, Category = "Afterlight") FAlMood Well;
	UPROPERTY(EditAnywhere, Category = "Afterlight") FAlMood Storm;
	UPROPERTY(EditAnywhere, Category = "Afterlight") FAlMood Night;
	/** Stops added by the player, -2 to 2. */
	UPROPERTY(EditAnywhere, Category = "Afterlight") float Exposure = 0;

	UPROPERTY(EditAnywhere, Category = "Afterlight") TObjectPtr<UMaterialInterface> Lens;
	/** The light function that dyes the sun under the glass ceiling. */
	UPROPERTY(EditAnywhere, Category = "Afterlight") TObjectPtr<UMaterialInterface> Pane;
	UPROPERTY(EditAnywhere, Category = "Afterlight") TObjectPtr<UMaterialInterface> Depths;
	UPROPERTY(EditAnywhere, Category = "Afterlight") TObjectPtr<UCurveFloat> Iris;
	UPROPERTY(EditAnywhere, Category = "Afterlight") TObjectPtr<UMaterialParameterCollection> World;

	UPROPERTY(VisibleAnywhere) TObjectPtr<UDirectionalLightComponent> Sun;
	UPROPERTY(VisibleAnywhere) TObjectPtr<USkyAtmosphereComponent> Atmosphere;
	UPROPERTY(VisibleAnywhere) TObjectPtr<USkyLightComponent> SkyLight;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UExponentialHeightFogComponent> Fog;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UVolumetricCloudComponent> Clouds;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UPostProcessComponent> Grade;

	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> LensNow;

private:
	void Apply(const FAlMood& Mood);
	void Dye(bool bGlass);
	bool bDyed = false;

	FAlMood Current;
	float Flash = 0, NextStrike = 9;
};
