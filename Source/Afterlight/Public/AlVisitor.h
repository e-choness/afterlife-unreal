#pragma once

#include "GameFramework/Character.h"
#include "AlVisitor.generated.h"

class AAlMover;
class AAlPool;
class AAlUse;
class UCameraComponent;
class UInputAction;
class UInputMappingContext;
class USkeletalMeshComponent;
class USpotLightComponent;
struct FInputActionValue;

/** How the visitor met the ground: the sounds and the wet prints listen. */
DECLARE_MULTICAST_DELEGATE_ThreeParams(FAlStep, const FVector& /*Where*/, float /*Speed, m/s*/, float /*Water over the ground, m*/);
/** Into the water, out of it, a stroke. */
DECLARE_MULTICAST_DELEGATE_TwoParams(FAlSplash, const FVector& /*Where*/, float /*Strength, 0 to 1*/);

/**
 * The person who walks, climbs and swims through the baths: a MetaHuman, seen from their own eyes or over the
 * shoulder. Pace, stride, breath and buoyancy are the web version's.
 */
UCLASS()
class AFTERLIGHT_API AAlVisitor : public ACharacter
{
	GENERATED_BODY()

public:
	AAlVisitor();
	virtual void BeginPlay() override;
	virtual void Tick(float Seconds) override;
	virtual void SetupPlayerInputComponent(UInputComponent* Input) override;
	virtual void PossessedBy(AController* NewController) override;

	/** Stands the visitor at one of the chapters' starting points. */
	bool GoTo(FName Start);
	/** What the hand would do now, for the screen; empty when nothing is in reach. */
	const FText& Offer() const { return Offered; }
	/** The body as it is posed now. */
	const USkeletalMeshComponent* Figure() const { return Skin; }
	bool IsUnderwater() const;
	bool IsSwimming() const { return bSwims; }
	float Exertion() const { return Effort; }

	FAlStep OnStep;
	FAlSplash OnSplash;

	UPROPERTY(VisibleAnywhere) TObjectPtr<UCameraComponent> Eye;
	UPROPERTY(VisibleAnywhere) TObjectPtr<USpotLightComponent> Torch;
	/** The MetaHuman. */
	UPROPERTY(EditAnywhere, Category = "Afterlight") TSoftClassPtr<AActor> Person;

	/** Settings, 0 to 1 or in their own units. */
	float LookSpeed = 1, Motion = 1, FieldOfView = 74;
	bool bInvertLook = false;
	/** The flashlight, and whether its light bounces. */
	bool bTorch = false, bBounce = true;

private:
	void Move(const FInputActionValue& Value);
	void Look(const FInputActionValue& Value);
	void Use();
	void ThrowOrPush();
	void Grab(AAlMover* What);
	void Drop(const FVector& Push);
	void DressUp();
	void Swim(float Seconds);
	void Walk(float Seconds);
	bool TryVault();
	bool TryLadder();
	void Climb(float Seconds);
	void PoseEye(float Seconds);
	void Reach();
	void Sit(const class AAlUse* Seat);
	void StepDown();
	void StartClimb(const FVector& Goal, float Seconds);

	UPROPERTY() TObjectPtr<UInputMappingContext> Keys;
	UPROPERTY() TObjectPtr<UInputAction> MoveKey;
	UPROPERTY() TObjectPtr<UInputAction> LookKey;
	UPROPERTY() TObjectPtr<UInputAction> TurnKey;
	UPROPERTY() TObjectPtr<UInputAction> RunKey;
	UPROPERTY() TObjectPtr<UInputAction> LowKey;
	UPROPERTY() TObjectPtr<UInputAction> JumpKey;
	UPROPERTY() TObjectPtr<UInputAction> UseKey;
	UPROPERTY() TObjectPtr<UInputAction> ThrowKey;
	UPROPERTY() TObjectPtr<UInputAction> TorchKey;
	UPROPERTY() TObjectPtr<UInputAction> BounceKey;
	UPROPERTY() TObjectPtr<UInputAction> ViewKey;
	UPROPERTY() TObjectPtr<UInputAction> PauseKey;
	UPROPERTY() TObjectPtr<UInputAction> ScreenKey;

	UPROPERTY(Transient) TObjectPtr<AActor> Body;
	UPROPERTY(Transient) TObjectPtr<USkeletalMeshComponent> Skin;
	UPROPERTY(Transient) TObjectPtr<AAlMover> Held;
	UPROPERTY(Transient) TObjectPtr<AActor> InReach;
	/** Everything a hand could work or take, gathered once. */
	TArray<TWeakObjectPtr<AActor>> Usable;
	UPROPERTY(Transient) TObjectPtr<const AAlPool> Pool;

	FText Offered;
	FVector2D Wish = FVector2D::ZeroVector;
	FVector From, To; // a climb
	FVector TorchAim = FVector::ForwardVector;
	float ClimbTime = -1, ClimbFor = 1;
	/** On a seat: down until a step or a jump gets them up. */
	bool bSeated = false;
	bool bLadder = false, bLadderDown = false, bRun = false, bLow = false, bRise = false, bSwims = false, bThird = false, bWasUnder = false;
	/** Steps taken; the head's motion follows it. */
	float Stride = .47f, HeelAge = 1, Speed = 0, Effort = 0, Breath = 0, Roll = 0, Nod = 0, Weight = 0, Low = 0, LandAge = 9, LandForce = 0, Stroke = 0, Sink = 0, LastYaw = 0, Behind = 0, LensFloor = 0, AirTime = 0, TorchAge = 9;
	/** Metres of water over the ground. */
	float WaterDepth = 0;
	bool bHeadShown = false;
};
