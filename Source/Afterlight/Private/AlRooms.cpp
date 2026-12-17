#include "AlRooms.h"

#include "Engine/World.h"
#include "Components/StaticMeshComponent.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"

bool UAlRooms::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* World = Cast<UWorld>(Outer);
	return World && World->IsGameWorld();
}

void UAlRooms::OnWorldBeginPlay(UWorld& World)
{
	Super::OnWorldBeginPlay(World);
	for (TActorIterator<AActor> It(&World); It; ++It)
		for (const FName& Tag : It->Tags)
			if (Tag.ToString().Contains(TEXT("/")))
			{
				FName Part = Tag;
				// The hall's yard stands partly where the changing rooms are, beyond the passage doors. Those pieces
				// go as soon as the eye leaves the hall, or the open doors would show hedges in place of lockers.
				if (Tag == TEXT("hall/yard"))
				{
					const FBox Box = It->GetComponentsBoundingBox(true);
					const FBox Rooms(FVector(-1400, -6000, -200), FVector(600, -4200, 600));
					if (Box.IsValid && Box.Intersect(Rooms)) Part = TEXT("hall/yard beyond");
				}
				Parts.FindOrAdd(Part).Pieces.Add(*It);
			}
}

int32 UAlRooms::AreaOf(const FVector& P)
{
	const double X = P.X / 100, Y = P.Z / 100, Z = P.Y / 100; // the web version's axes
	if (Z < -226.8 || (Z < -223.9 && X > 16.285)) return Nocturne;
	if (Z < -165.5 || (X > 17 && X < 25.26 && Z < -159.8)) return Marees;
	if (Z < -96.1 || (Z < -90.5 && Y < -1.32)) return Theatre;
	return Z < -31.67 ? Second : Hall;
}

int32 UAlRooms::Neighbours(const FVector& P, int32 T)
{
	const double X = P.X / 100, Y = P.Z / 100, Z = P.Y / 100;
	const int32 D = AreaOf(P);
	// Close to a doorway both sides are there, and stay a little longer than they took to come.
	if (D <= 2 && X < 6.1 && Z < (T & 2 ? -16 : -20) && Z > (T & 1 ? -55 : -47)) return Hall | Second;
	if ((D == Second || D == Theatre) && Y < -1.32 && X > (T & 2 ? 3.5 : 5.1) && Z < -66 && Z > -101.4) return Second | Theatre;
	if ((D == Theatre && Y > -1.24 && X > (T & 8 ? 11.8 : 16.5) && Z < (T & 8 ? -131 : -141)) || (D == Marees && X > 17 && X < 29 && Z > (T & 4 ? -178 : -171.3))) return Theatre | Marees;
	if ((D == Marees || D == Nocturne) && Z < -214 && Z > -238.7) return X < 15.51 ? Marees : X > 17.41 ? Nocturne : T == Marees || T == Nocturne ? T : D;
	return D;
}

bool UAlRooms::Shows(FName Part, const FVector& P, int32 Areas)
{
	FString Area, Name;
	Part.ToString().Split(TEXT("/"), &Area, &Name);
	const double X = P.X / 100, Z = P.Y / 100;
	const int32 Here = AreaOf(P);
	if (Area == TEXT("hall")) return (Areas & Hall) && (Name != TEXT("yard") || Z > -42) && (Name != TEXT("yard beyond") || Z > -31.9);
	if (Area == TEXT("theatre")) return (Areas & Theatre) && (Name != TEXT("outside") || Here == Theatre);
	if (Area == TEXT("marees")) return (Areas & Marees) && (Here == Marees || (Name != TEXT("horizon") && Name != TEXT("hotel")));
	if (Area == TEXT("nocturne")) return (Areas & Nocturne) != 0;
	if (Area == TEXT("gallery")) return (Areas & (Marees | Nocturne)) != 0;
	if (!(Areas & Second)) return false;
	// The Iris hall and the way to it.
	const bool bIris = (X > 12.1 && Z > -67.45) || (X > 7.72 && Z > -57.45);
	const bool bPool = !bIris || Z < -60.5;
	if (Name == TEXT("court") || Name == TEXT("basin") || Name == TEXT("lantern") || Name == TEXT("sculpture")) return (bIris && Z > -67.5) || (X > 12.1 && X < 18.5 && Z > -69.2);
	if (Name == TEXT("link")) return bIris || (X > 9 && Z > -76);
	if (Name == TEXT("gardens") || Name == TEXT("east")) return bPool && !bIris && Z < -41.26 && Here == Second;
	if (Name == TEXT("passage") || Name == TEXT("changing") || Name == TEXT("showers")) return !bIris && (X < 6.2 || Z < -58);
	return bPool;
}

void UAlRooms::Tick(float Seconds)
{
	Super::Tick(Seconds);
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	if (!Player) return;
	FVector Eye;
	FRotator Unused;
	Player->GetPlayerViewPoint(Eye, Unused);
	Areas = Neighbours(Eye, Areas);
	for (auto& [Name, Part] : Parts)
	{
		const bool bShow = Shows(Name, Eye, Areas);
		if (bShow == Part.bShown) continue;
		Part.bShown = bShow;
		for (const TWeakObjectPtr<AActor>& Piece : Part.Pieces)
		{
			if (!Piece.IsValid()) continue;
			// The halls overlap in space: one that is hidden must not stand in the light of the one that is shown.
			Piece->ForEachComponent<UStaticMeshComponent>(false, [bShow, &Part](UStaticMeshComponent* C)
			{
				if (bShow ? !Part.Lit.Contains(C) : !C->bAffectDynamicIndirectLighting) return; // some never are part of it
				if (!bShow) Part.Lit.Add(C);
				C->bAffectDynamicIndirectLighting = C->bAffectDistanceFieldLighting = bShow;
				C->SetVisibleInRayTracing(bShow);
				C->MarkRenderStateDirty();
			});
			Piece->SetActorHiddenInGame(!bShow);
		}
	}
}
