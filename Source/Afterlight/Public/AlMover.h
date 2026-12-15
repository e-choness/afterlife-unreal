#pragma once

#include "GameFramework/Actor.h"
#include "AlMover.generated.h"

class UStaticMeshComponent;

UENUM()
enum class EAlMover : uint8
{
	/** Swings on its hinge when somebody passes. */
	Door,
	/** The hand of a clock. */
	Hand,
	/** The curtain of water under the mushroom. */
	Curtain,
	/** A float, a ball, a board: physics carries it and the water holds it up. */
	Toy,
	/** Moored things that only rock: lane lines and what hangs in the cinema's tank. */
	Moored
};

/** Anything the web build keeps in its table of moving things. */
UCLASS()
class AFTERLIGHT_API AAlMover : public AActor
{
	GENERATED_BODY()

public:
	AAlMover();
	virtual void BeginPlay() override;
	virtual void Tick(float Seconds) override;

	UPROPERTY(EditAnywhere, Category = "Afterlight") EAlMover Kind = EAlMover::Moored;
	/** Seconds a clock hand takes to go round. */
	UPROPERTY(EditAnywhere, Category = "Afterlight") float Period = 0;
	/** -1 or 1: which way a door leaf opens. */
	UPROPERTY(EditAnywhere, Category = "Afterlight") float Swing = 1;
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Body;
	/** The see-through parts. */
	UPROPERTY(VisibleAnywhere) TObjectPtr<UStaticMeshComponent> Glass;

	/** Held by the player. */
	void Hold(bool bHeld);
	/** A hand on it: pushes a float, opens the curtain. */
	void Touch(const FVector& Direction, float Strength);

private:
	void Float(float Seconds);
	FTransform Rest;
	FVector Half = FVector(20), Middle = FVector::ZeroVector;
	float Angle = 0, Speed = 0, Seed = 0, Wetness = 0;
	bool bHeld = false, bOpen = true;
};
