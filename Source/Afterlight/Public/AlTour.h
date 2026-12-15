#pragma once

#include "Subsystems/WorldSubsystem.h"
#include "AlTour.generated.h"

/**
 * Takes pictures of the chapters without anybody playing, then quits (tools/tour.ps1):
 * -altour=marees,iris -alwait=6. "all" is every chapter. Pictures go to Saved/Tour.
 */
UCLASS()
class UAlTour : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void OnWorldBeginPlay(UWorld& World) override;
	virtual void Tick(float Seconds) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UAlTour, STATGROUP_Tickables); }

private:
	void Next();
	TArray<FName> Stops;
	UPROPERTY() TObjectPtr<class ACameraActor> Eye;
	int32 Index = -1;
	float Wait = 6, Left = 0;
	bool bShot = false;
};
