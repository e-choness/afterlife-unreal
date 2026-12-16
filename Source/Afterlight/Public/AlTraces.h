#pragma once

#include "Subsystems/WorldSubsystem.h"
#include "AlTraces.generated.h"

class UDecalComponent;
class UMaterialInstanceDynamic;
class UStaticMeshComponent;

/** What a visitor leaves behind: spray where the water is broken, and wet footprints that dry on the tiles. */
UCLASS()
class AFTERLIGHT_API UAlTraces : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void OnWorldBeginPlay(UWorld& World) override;
	virtual void Deinitialize() override;
	virtual void Tick(float Seconds) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UAlTraces, STATGROUP_Tickables); }

private:
	void Spray(const FVector& Where, float Strength);
	void Step(const FVector& Where, float Speed, float Water);

	UPROPERTY() TObjectPtr<AActor> Keeper;
	UPROPERTY() TArray<TObjectPtr<UStaticMeshComponent>> Sprays;
	UPROPERTY() TArray<TObjectPtr<UDecalComponent>> Prints;
	UPROPERTY() TArray<TObjectPtr<UMaterialInstanceDynamic>> Inks;
	TArray<float> Wet;
	TWeakObjectPtr<class AAlVisitor> Visitor;
	FDelegateHandle OnDisturb;
	int32 NextSpray = 0, NextPrint = 0;
	/** How much water the feet still carry. */
	float Soaked = 0;
	bool bLeft = false;
};
