#include "AlPool.h"

#include "AlWaves.h"

#include "Components/StaticMeshComponent.h"
#include "Engine/World.h"
#include "Materials/MaterialInstanceDynamic.h"

static TArray<TWeakObjectPtr<const AAlPool>> Pools;

AAlPool::AAlPool()
{
	PrimaryActorTick.bCanEverTick = true;
	Surface = CreateDefaultSubobject<UStaticMeshComponent>(TEXT("Surface"));
	RootComponent = Surface;
	Surface->SetMobility(EComponentMobility::Movable);
	Surface->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Surface->SetCastShadow(false);
}

void AAlPool::BeginPlay()
{
	Super::BeginPlay();
	FAlBreaker::Lead = 0; // a new game: the machine keeps its own time again
	Pools.RemoveAll([](const TWeakObjectPtr<const AAlPool>& P) { return !P.IsValid(); });
	Pools.Add(this);
	Look = Surface->CreateDynamicMaterialInstance(0);
	SetActorTickEnabled(bWaves && Look);
}

double FAlBreaker::Lead = 0;

void FAlBreaker::Call(double Seconds)
{
	if (At(Seconds).Height > .05f) return; // one is running
	// On to the next cycle that rolls out (every third draws the water back), just before its wave sets off.
	double T = Seconds + Lead;
	int64 Cycle = int64(FMath::FloorToDouble(T / 45)) + 1;
	if (Cycle % 3 == 2) ++Cycle;
	Lead += 45. * Cycle + 3.4 - T;
}

FAlBreaker FAlBreaker::At(double Seconds)
{
	Seconds += Lead;
	auto Bell = [](float A, float B, float C, float D, float X) { return FMath::SmoothStep(A, B, X) * (1 - FMath::SmoothStep(C, D, X)); };
	const int64 Cycle = int64(FMath::FloorToDouble(Seconds / 45));
	const float Phase = float(Seconds - 45. * Cycle);
	const bool bBack = Cycle % 3 == 2; // every third wave is the pumps drawing the water out again
	const float Run = bBack ? 15 - Phase : Phase - 4, D = FMath::Clamp(Run, -.73f, 11.45f);
	FAlBreaker B;
	B.Direction = bBack ? -1 : 1;
	B.Crest = -36 + D * (4.87f - .145f * D);
	B.Height = Bell(-.44f, 1.63f, 9.23f, 11.46f, Run);
	B.Broken = Bell(-22.8f, -11.43f, -5.7f, -.3f, B.Crest);
	return B;
}

void AAlPool::Tick(float Seconds)
{
	Super::Tick(Seconds);
	const FAlBreaker B = FAlBreaker::At(GetWorld()->GetTimeSeconds());
	Look->SetVectorParameterValue(TEXT("Breaker"), FLinearColor(B.Crest, B.Direction, B.Height, B.Broken));
}

float AAlPool::HeightAt(const FVector& P) const
{
	const UAlWaves* Waves = GetWorld()->GetSubsystem<UAlWaves>();
	const float Local = Waves ? Waves->HeightAt(this, P) : 0.f;
	if (!bWaves) return Top + Local;
	const double T = GetWorld()->GetTimeSeconds();
	// The same shape the water material gives the mesh (Shaders/AfterlightWater.ush).
	const FAlBreaker B = FAlBreaker::At(T);
	const double Z = (P.Y - Plan.Max.Y) / 100 + .6, X = P.X / 100;
	const double D = (Z - B.Crest - .35 * FMath::Sin(X * .49 + T * .4)) * B.Direction;
	const double Face = D > 0 ? FMath::Exp(-D * D * 1.45) : FMath::Exp(-D * D * .13);
	return Top + Local + float(100 * B.Height * .95 * Face) + float(1.1 * (FMath::Sin(X * 1.63 - T * 1.67) + .45 * FMath::Sin(X * 3.78 + T * .79)));
}

const AAlPool* AAlPool::Find(const UWorld* World, const FVector& P, double Margin)
{
	// Every float asks, every frame: searching the world for pools each time took longer than drawing it.
	for (const TWeakObjectPtr<const AAlPool>& Pool : Pools)
		if (const AAlPool* It = Pool.Get(); It && It->GetWorld() == World && It->Holds(P, Margin)) return It;
	return nullptr;
}

AAlPool::FOnDisturb AAlPool::OnDisturb;

void AAlPool::ShowWaves(UTexture* Ripples, UTexture* Slopes, const FLinearColor& Domain)
{
	if (!Look) return;
	if (Ripples) Look->SetTextureParameterValue(TEXT("Ripples"), Ripples);
	if (Slopes) Look->SetTextureParameterValue(TEXT("Slopes"), Slopes);
	Look->SetVectorParameterValue(TEXT("Domain"), Domain);
}

void AAlPool::Disturb(const FVector& P, float Strength)
{
	OnDisturb.Broadcast(FVector(P.X, P.Y, HeightAt(P)), Strength);
	if (UAlWaves* Waves = GetWorld()->GetSubsystem<UAlWaves>(); Waves && Waves->Active() == this)
	{
		// A blow to the water: a crater that the simulation turns into rings, and a lip of water thrown up around it.
		Waves->Splash(P, Strength);
		return;
	}
	if (!Look) return;
	const float T = GetWorld()->GetTimeSeconds();
	if (Strength < .5f && T - LastRing < .12f) return;
	LastRing = T;
	// x and y in metres, when, how strong. The material adds up eight rings.
	Look->SetVectorParameterValue(FName(TEXT("Ring"), NextRing + 1), FLinearColor(P.X / 100, P.Y / 100, T, Strength));
	NextRing = (NextRing + 1) % 8;
}
