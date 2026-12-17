#pragma once

#include "Subsystems/WorldSubsystem.h"
#include "AlSound.generated.h"

class AAlMover;
class AAlUse;
class UAudioComponent;
class UReverbEffect;
class USoundAttenuation;
class USoundBase;

/**
 * Everything that is heard: the air of each room, blended as the listener walks; what hums, runs and breaks at its
 * own place; steps by what is underfoot; thunder after its distance.
 */
UCLASS()
class AFTERLIGHT_API UAlSound : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void OnWorldBeginPlay(UWorld& World) override;
	virtual void Deinitialize() override;
	virtual void Tick(float Seconds) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UAlSound, STATGROUP_Tickables); }

	/** One sound at a place, with the room's echo. */
	UAudioComponent* Play(FName Sound, const FVector& Where, float Volume = 1, float Pitch = 1, USoundAttenuation* Shape = nullptr);

private:
	USoundBase* Find(FName Sound);
	void Step(const FVector& Where, float Speed, float Water);
	void Splash(const FVector& Where, float Strength);
	void Knock(AAlMover* What, const FVector& Where, float Strength);
	void Used(AAlUse* What);
	void Thunder(float Distance);
	/** How loud each room's air is where the listener stands. */
	static TMap<FName, float> Air(const FVector& At);
	void Echo(const FVector& At);
	UAudioComponent* Source(FName Sound, const FVector& Where, float Volume);

	UPROPERTY() TMap<FName, TObjectPtr<USoundBase>> Sounds;
	UPROPERTY() TMap<FName, TObjectPtr<UAudioComponent>> Beds;
	/** What the usable things play while they are on. */
	UPROPERTY() TMap<TObjectPtr<AActor>, TObjectPtr<UAudioComponent>> Running;
	UPROPERTY() TObjectPtr<UAudioComponent> Surf;
	UPROPERTY() TObjectPtr<UAudioComponent> Fountain;
	UPROPERTY() TObjectPtr<USoundAttenuation> Near;
	/** One's own steps: close and dry, the room gives back only a little of them. */
	UPROPERTY() TObjectPtr<USoundAttenuation> Feet;
	UPROPERTY() TObjectPtr<USoundAttenuation> Far;
	UPROPERTY() TArray<TObjectPtr<UReverbEffect>> Rooms;
	TWeakObjectPtr<AAlMover> Curtain;
	TWeakObjectPtr<class AAlVisitor> Visitor;
	FDelegateHandle OnUse, OnKnock;
	float NextDrip = 4, Deep = 0;
	int32 Room = -1, LastStep = 0;
};
