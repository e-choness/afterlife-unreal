#pragma once

#include "GameFramework/Actor.h"
#include "AlPool.generated.h"

class UMaterialInstanceDynamic;
class UStaticMeshComponent;
class UTexture;

/** A body of water with straight sides: what swims, floats and splashes asks it where the surface is. */
UCLASS()
class AFTERLIGHT_API AAlPool : public AActor
{
	GENERATED_BODY()

public:
	AAlPool();

	/** Corners on the ground plan, and the heights of the surface and of the deepest bed, in centimetres. */
	UPROPERTY(EditAnywhere, Category = "Afterlight") FBox2D Plan = FBox2D(FVector2D(-100), FVector2D(100));
	UPROPERTY(EditAnywhere, Category = "Afterlight") float Top = 0;
	UPROPERTY(EditAnywhere, Category = "Afterlight") float Bottom = -200;
	/** What a metre of water takes from red, green and blue. */
	UPROPERTY(EditAnywhere, Category = "Afterlight") FLinearColor Absorption = FLinearColor(.227f, .063f, .03f);
	/** The wave basin of Les Marées, where a breaker crosses every 45 seconds. */
	UPROPERTY(EditAnywhere, Category = "Afterlight") bool bWaves = false;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Surface;

	bool Holds(const FVector& P, double Margin = 0) const
	{
		return P.X > Plan.Min.X + Margin && P.X < Plan.Max.X - Margin && P.Y > Plan.Min.Y + Margin && P.Y < Plan.Max.Y - Margin && P.Z > Bottom - 60;
	}
	/** Height of the water over a place. */
	float HeightAt(const FVector& P) const;
	/** The pool that holds a place, if any. */
	static const AAlPool* Find(const UWorld* World, const FVector& P, double Margin = 0);

	/** Something touched the water: rings spread from there. */
	void Disturb(const FVector& P, float Strength);
	/** Told of every blow to the water: the spray listens. */
	DECLARE_MULTICAST_DELEGATE_TwoParams(FOnDisturb, const FVector& /*On the surface*/, float /*Strength*/);
	static FOnDisturb OnDisturb;
	/** The waves of the simulation (UAlWaves) on this water, or none: the domain's centre and side in metres, and whether it is on. */
	void ShowWaves(UTexture* Ripples, UTexture* Slopes, const FLinearColor& Domain);
	virtual void BeginPlay() override;
	virtual void Tick(float Seconds) override;

private:
	UPROPERTY(Transient) TObjectPtr<UMaterialInstanceDynamic> Look;
	int32 NextRing = 0;
	float LastRing = -1;
};

/** The breaker of the wave basin, as the web build times it: it rolls in, rolls back out, and rests. */
struct AFTERLIGHT_API FAlBreaker
{
	/** Metres from the beach (0) to the deep end (-36). */
	float Crest = -36;
	float Direction = 1, Height = 0, Broken = 0;
	static FAlBreaker At(double Seconds);
	/** The wave machine's button: the next wave rolls out at once instead of at its time. */
	static void Call(double Seconds);
	/** Seconds the machine has been run ahead of the clock. */
	static double Lead;
};
