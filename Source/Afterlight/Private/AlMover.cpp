#include "AlMover.h"

#include "AlPool.h"
#include "AlWaves.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"

AAlMover::AAlMover()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.TickGroup = TG_PrePhysics;
	Body = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Body"));
	RootComponent = Body;
	Body->SetMobility(EComponentMobility::Movable);
	Glass = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Glass"));
	Glass->SetupAttachment(Body);
	Glass->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Glass->SetCastShadow(false);
	for (UStaticMeshComponent* C : { Body.Get(), Glass.Get() })
	{
		C->SetGenerateOverlapEvents(false);
		C->SetCanEverAffectNavigation(false);
	}
}

void AAlMover::BeginPlay()
{
	Super::BeginPlay();
	Rest = GetActorTransform();
	Seed = FMath::Frac(Rest.GetLocation().X * .137 + Rest.GetLocation().Y * .071) * 9;
	const UStaticMesh* Shape = Body->GetStaticMesh() ? Body->GetStaticMesh() : Glass->GetStaticMesh();
	if (Shape)
	{
		const FBox Box = Shape->GetBoundingBox();
		Half = Box.GetExtent();
		Middle = Box.GetCenter();
	}
	if (Kind == EAlMover::Toy && Body->GetStaticMesh())
	{
		Body->SetCollisionProfileName(TEXT("PhysicsActor"));
		Body->SetSimulatePhysics(true);
		// Blown-up vinyl: a few hundred grams, however large.
		Body->SetMassOverrideInKg(NAME_None, FMath::Clamp(float(Half.X * Half.Y * Half.Z) * 2.2e-5f, .25f, 5.f));
		Body->SetLinearDamping(.12f);
		Body->SetAngularDamping(.35f);
		Body->SetUseCCD(true);
		// Nobody can stand on a swimming ring: whoever lands on one slides off, and does not take on its bounce.
		Body->CanCharacterStepUpOn = ECB_No;
		Body->SetWalkableSlopeOverride(FWalkableSlopeOverride(WalkableSlope_Unwalkable, 0));
		Body->SetNotifyRigidBodyCollision(true);
		Body->OnComponentHit.AddDynamic(this, &AAlMover::Hit);
	}
	else if (Kind == EAlMover::Door)
	{
		// The leaf stops toys and the camera, but makes way for the visitor by itself (Tick): a body it pushed back against.
		Body->SetCollisionProfileName(TEXT("BlockAllDynamic"));
		Body->SetCollisionResponseToChannel(ECC_Pawn, ECR_Ignore);
		if (Shape)
		{
			const FBox Box = Shape->GetBoundingBox();
			Reach = FMath::Clamp(float(FMath::Max(FMath::Abs(Box.Min.X), FMath::Abs(Box.Max.X)) * FMath::Abs(Rest.GetScale3D().X)), 40.f, 220.f);
		}
	}
	else Body->SetCollisionProfileName(TEXT("NoCollision"));
}

AAlMover::FOnKnock AAlMover::OnKnock;

void AAlMover::Hit(UPrimitiveComponent*, AActor*, UPrimitiveComponent*, FVector Impulse, const FHitResult& At)
{
	const float Strength = float(Impulse.Size() / FMath::Max(.1f, Body->GetMass())) / 500;
	const double Now = GetWorld()->GetTimeSeconds();
	if (Strength < .08f || Now - LastKnock < .12) return;
	LastKnock = Now;
	OnKnock.Broadcast(this, At.ImpactPoint, FMath::Min(1.f, Strength));
}

void AAlMover::Hold(bool bNow)
{
	bHeld = bNow;
	if (Kind == EAlMover::Toy) Body->SetEnableGravity(!bNow);
}

void AAlMover::Touch(const FVector& Direction, float Strength)
{
	if (Kind == EAlMover::Toy) Body->AddImpulse(Direction * Strength, NAME_None, true);
	else if (Kind == EAlMover::Curtain) bOpen = !bOpen;
}

/** Holds a float up at four corners, so that it rolls, tips and rights itself. */
void AAlMover::Float(float Seconds)
{
	const FTransform T = Body->GetComponentTransform();
	const FVector Centre = T.TransformPosition(Middle);
	const AAlPool* Pool = AAlPool::Find(GetWorld(), Centre, -30);
	if (!Pool) return;
	const float Mass = Body->GetMass();
	const double Draught = FMath::Min(6., Half.Z * .35); // how deep it sits
	int32 Wet = 0;
	for (int32 Corner = 0; Corner < 4; ++Corner)
	{
		const FVector P = T.TransformPosition(Middle + FVector(Half.X * (Corner & 1 ? .7 : -.7), Half.Y * (Corner & 2 ? .7 : -.7), 0));
		const double Under = Pool->HeightAt(P) - (P.Z - FMath::Min(Half.Z, 25.));
		if (Under <= 0) continue;
		++Wet;
		const FVector V = Body->GetPhysicsLinearVelocityAtPoint(P);
		const double Lift = 980 * FMath::Min(3.5, Under / Draught) - V.Z * 5.5;
		Body->AddForceAtLocation(FVector(-V.X * .55, -V.Y * .55, Lift) * (Mass * .25f), P);
	}
	if (!Wet) { Wetness = 0; return; }
	if (Wetness <= 0 && Body->GetPhysicsLinearVelocity().Z < -60) const_cast<AAlPool*>(Pool)->Disturb(Centre, FMath::Clamp(float(-Body->GetPhysicsLinearVelocity().Z) / 300, .3f, 1.2f));
	Wetness = 1;
	if (UAlWaves* Waves = GetWorld()->GetSubsystem<UAlWaves>(); Waves && Waves->Active() == Pool)
	{
		Waves->Wake(FVector(Centre.X, Centre.Y, Pool->Top), Body->GetPhysicsLinearVelocity(), float(FMath::Max(Half.X, Half.Y)) * .8f, Seconds);
		// The waves' slope carries it downhill.
		const double E = FMath::Max(Half.X, Half.Y) * .6;
		const FVector2D Slope((Pool->HeightAt(Centre + FVector(E, 0, 0)) - Pool->HeightAt(Centre - FVector(E, 0, 0))) / (2 * E), (Pool->HeightAt(Centre + FVector(0, E, 0)) - Pool->HeightAt(Centre - FVector(0, E, 0))) / (2 * E));
		Body->AddForce(FVector(-Slope * 980 * .6, 0), NAME_None, true);
	}
	Body->AddTorqueInRadians(-Body->GetPhysicsAngularVelocityInRadians() * Mass * Half.SizeSquared2D() * .5f);
	// Slow eddies keep the whole surface wandering.
	const double Time = GetWorld()->GetTimeSeconds();
	const FVector Eddy(FMath::Sin(Centre.Y * .004 + Time * .11 + Seed), FMath::Sin(Centre.X * .005 - Time * .09 + Seed), 0);
	Body->AddForce(Eddy * 2.4, NAME_None, true);
	if (Pool->bWaves)
	{
		const FAlBreaker B = FAlBreaker::At(Time);
		const double D = (Centre.Y - Pool->Plan.Max.Y) / 100 + .6 - B.Crest;
		if (FMath::Abs(D) < 2) Body->AddForce(FVector(0, B.Direction * B.Height * 420, 90), NAME_None, true);
	}
}

void AAlMover::Tick(float Seconds)
{
	Super::Tick(Seconds);
	// Nothing stirs in a hall that is not shown.
	if (IsHidden())
	{
		if (Kind == EAlMover::Toy && !bHeld && Body->IsAnyRigidBodyAwake()) Body->PutAllRigidBodiesToSleep();
		return;
	}
	const double Time = GetWorld()->GetTimeSeconds();
	switch (Kind)
	{
	case EAlMover::Toy:
		if (!bHeld) Float(Seconds);
		break;
	case EAlMover::Hand:
		// The clocks started at 19:35, the evening they were left.
		if (Period > 0) SetActorRotation(Rest.GetRotation() * FQuat(FVector::YAxisVector, (Period < 100 ? FMath::FloorToDouble(Time) : Time) / Period * UE_TWO_PI));
		break;
	case EAlMover::Curtain:
	{
		Angle = FMath::FInterpTo(Angle, bOpen ? 1.f : 0.f, Seconds, 2.5f);
		Body->SetVisibility(Angle > .02f, true);
		SetActorScale3D(FVector(.956 + .044 * Angle, .956 + .044 * Angle, FMath::Max(.01f, Angle)));
		break;
	}
	case EAlMover::Door:
	{
		// A double-acting leaf. Seen from the hinge, the visitor's body covers an arc; the leaf stays on the side of it
		// they came in on, so it opens ahead of them whichever way they go, rests against them, and swings shut
		// behind them, past the middle and back, once they are clear of it.
		const float Step = FMath::Min(Seconds, .03f);
		const float Was = Angle;
		Speed += (-9.f * Angle - 1.9f * Speed) * Step;
		Angle += Speed * Step;
		if (const APlayerController* Player = GetWorld()->GetFirstPlayerController())
			if (const APawn* Pawn = Player->GetPawn())
			{
				const FVector Local = Rest.InverseTransformPosition(Pawn->GetActorLocation());
				// In these terms the leaf points along (cos Angle, sin Angle).
				const FVector2D Q(Local.X * Swing, Local.Y);
				const double Far = Q.Size();
				const float Girth = Pawn->GetSimpleCollisionRadius() + 14; // the arms swing wider than the capsule
				if (Far > Reach + Girth || FMath::Abs(Local.Z) > 260) Side = 0;
				else
				{
					const float Bearing = float(FMath::Atan2(Q.Y, Q.X));
					const float Cover = Far > Girth ? FMath::Asin(Girth / float(Far)) : HALF_PI;
					if (Side == 0) Side = Bearing > Angle ? 1.f : -1.f;
					const float Limit = 1.75f;
					const float Bound = FMath::Clamp(Bearing - Side * Cover, -Limit, Limit);
					if (Side * (Angle - Bound) > 0)
					{
						if (FMath::Abs(Was) < .12f && Time - LastKnock > 3)
						{
							LastKnock = Time;
							OnKnock.Broadcast(this, GetActorLocation() + FVector(0, 0, 120), .6f);
						}
						Angle = Bound;
						Speed = FMath::Clamp((Angle - Was) / FMath::Max(Step, .001f), -6.f, 6.f);
					}
				}
			}
		Angle = FMath::Clamp(Angle, -1.75f, 1.75f);
		SetActorRotation(Rest.GetRotation() * FQuat(FVector::ZAxisVector, Angle * Swing));
		break;
	}
	default:
	{
		const double A = Time * .7 + Seed;
		FTransform T = Rest;
		T.AddToTranslation(FVector(0, 0, .8 * FMath::Sin(A) + .4 * FMath::Sin(A * 1.83)));
		T.SetRotation(FQuat(FRotator(.35 * FMath::Sin(A * .91), 0, .35 * FMath::Cos(A * 1.13))) * Rest.GetRotation());
		SetActorTransform(T);
	}
	}
}
