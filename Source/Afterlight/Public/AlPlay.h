#pragma once

#include "InputCoreTypes.h"
#include "Subsystems/WorldSubsystem.h"
#include "AlPlay.generated.h"

/**
 * Plays the game by a list of keys and takes pictures, then quits (tools/play.ps1):
 * -alplay=hold;W|wait;2|let;W|look;90;-10|tap;E|shot;name|say|go;iris|at;x;y;z   (metres of the web version)
 * "cost;name;5" logs the mean GPU and frame time over so many seconds.
 * "poke;x;z;1" drops something on the water at a place on the web plan, "poke;ahead;1" where the eye looks; "waves" logs the simulation.
 * "title" shows the first screen; "key;Down" sends a key through Slate, as the menus hear it.
 * "film;name;24" takes a picture of each of so many frames, "still" holds the head still.
 * Pictures go to Saved/Play; hear|...|heard;name records the sound to Saved/BouncedWavFiles; "say" logs where the visitor is and what is on offer.
 */
UCLASS()
class UAlPlay : public UTickableWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual bool ShouldCreateSubsystem(UObject* Outer) const override;
	virtual void OnWorldBeginPlay(UWorld& World) override;
	virtual void Tick(float Seconds) override;
	virtual TStatId GetStatId() const override { RETURN_QUICK_DECLARE_CYCLE_STAT(UAlPlay, STATGROUP_Tickables); }
	virtual bool IsTickableWhenPaused() const override { return true; }

private:
	void Press(const FKey& Key, bool bDown);
	TArray<FString> Lines;
	int32 At = 0;
	float Left = 5;
	FKey Tapped;
	FString Film;
	int32 Frame = 0, Frames = 0;
	FString Costed;
	double CostLeft = 0, GpuSum = 0, FrameSum = 0;
	int32 CostFrames = 0;
};
