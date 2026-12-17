#pragma once

#include "Animation/AnimInstance.h"
#include "Animation/AnimInstanceProxy.h"
#include "AlGait.generated.h"

class UAnimSequence;

/** What the visitor's body is doing, as the pose needs to know it. */
struct FAlGaitState
{
	/** Velocity in the body's own frame, cm/s. */
	FVector2f Velocity = FVector2f::ZeroVector;
	float Crouch = 0, Swim = 0, Stroke = 0, Air = 0, Climb = 0, Look = 0;
	/** Steps taken: a whole number at each heel. */
	float Stride = 0;
	float Time = 0, Reach = 0;
};

USTRUCT()
struct FAlGaitProxy : public FAnimInstanceProxy
{
	GENERATED_BODY()
	FAlGaitProxy() = default;
	FAlGaitProxy(UAnimInstance* Instance) : FAnimInstanceProxy(Instance) {}
	virtual void PreUpdate(UAnimInstance* Instance, float Seconds) override;
	virtual bool Evaluate(FPoseContext& Output) override;

private:
	FAlGaitState S;
	const class UAlGait* Set = nullptr;
	float Turn = 0;
};

/**
 * The walk of the MetaHuman: Unreal's own idle, walk and jog, stepped in time with the footfalls, then bent for
 * crouching, swimming, climbing and looking up and down.
 */
UCLASS(Transient)
class AFTERLIGHT_API UAlGait : public UAnimInstance
{
	GENERATED_BODY()

public:
	virtual void NativeInitializeAnimation() override;
	virtual FAnimInstanceProxy* CreateAnimInstanceProxy() override { return new FAlGaitProxy(this); }

	FAlGaitState State;
	UPROPERTY(Transient) TObjectPtr<UAnimSequence> Idle;
	/** Forward, backward, left, right. */
	UPROPERTY(Transient) TObjectPtr<UAnimSequence> Walk[4];
	UPROPERTY(Transient) TObjectPtr<UAnimSequence> Jog[4];
	UPROPERTY(Transient) TObjectPtr<UAnimSequence> Fall;
	/** Where in each clip one pair of steps lies: from one landing of the left foot to the next. */
	struct FPair { float From = 0, For = 1; };
	FPair WalkPair[4], JogPair[4];
};
