#include "AlTraces.h"
#include "AlPool.h"
#include "AlVisitor.h"

#include "Components/DecalComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"

bool UAlTraces::ShouldCreateSubsystem(UObject* Outer) const
{
	const UWorld* W = Cast<UWorld>(Outer);
	return W && W->IsGameWorld() && !IsRunningCommandlet();
}

void UAlTraces::OnWorldBeginPlay(UWorld& World)
{
	Super::OnWorldBeginPlay(World);
	Keeper = World.SpawnActor<AActor>();
	Keeper->SetRootComponent(NewObject<USceneComponent>(Keeper));
	Keeper->GetRootComponent()->RegisterComponent();
	UStaticMesh* Drops = LoadObject<UStaticMesh>(nullptr, TEXT("/Game/Afterlight/World/SM_Spray.SM_Spray"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	UMaterialInterface* Print = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Afterlight/Materials/M_Print.M_Print"), nullptr, LOAD_NoWarn | LOAD_Quiet);
	for (int32 I = 0; Drops && I < 10; ++I)
	{
		UStaticMeshComponent* C = NewObject<UStaticMeshComponent>(Keeper);
		C->SetStaticMesh(Drops);
		C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		C->SetCastShadow(false);
		C->SetVisibleInRayTracing(false);
		C->SetupAttachment(Keeper->GetRootComponent());
		C->RegisterComponent();
		C->CreateDynamicMaterialInstance(0);
		C->SetVisibility(false);
		Sprays.Add(C);
	}
	for (int32 I = 0; Print && I < 48; ++I)
	{
		UDecalComponent* C = NewObject<UDecalComponent>(Keeper);
		C->DecalSize = FVector(6, 15, 6.5);
		C->SetupAttachment(Keeper->GetRootComponent());
		C->RegisterComponent();
		UMaterialInstanceDynamic* Ink = UMaterialInstanceDynamic::Create(Print, this);
		C->SetDecalMaterial(Ink);
		C->SetVisibility(false);
		Prints.Add(C);
		Inks.Add(Ink);
		Wet.Add(0);
	}
	OnDisturb = AAlPool::OnDisturb.AddUObject(this, &UAlTraces::Spray);
}

void UAlTraces::Deinitialize()
{
	AAlPool::OnDisturb.Remove(OnDisturb);
	Super::Deinitialize();
}

void UAlTraces::Spray(const FVector& Where, float Strength)
{
	if (Sprays.IsEmpty() || Strength < .28f) return;
	UStaticMeshComponent* C = Sprays[NextSpray++ % Sprays.Num()];
	C->SetWorldLocation(Where);
	C->SetVisibility(true);
	if (UMaterialInstanceDynamic* Look = Cast<UMaterialInstanceDynamic>(C->GetMaterial(0)))
	{
		Look->SetVectorParameterValue(TEXT("Origin"), FLinearColor(Where));
		Look->SetScalarParameterValue(TEXT("Start"), GetWorld()->GetTimeSeconds());
		Look->SetScalarParameterValue(TEXT("Strength"), FMath::Min(1.25f, Strength * .8f));
	}
}

void UAlTraces::Step(const FVector& Where, float Speed, float Water)
{
	if (Water > .004f) { Soaked = FMath::Max(Soaked, FMath::Min(1.f, .45f + Water * 2)); return; }
	if (Water < 0 || Soaked < .06f || Prints.IsEmpty()) return;
	FHitResult Floor;
	if (!GetWorld()->LineTraceSingleByChannel(Floor, Where + FVector(0, 0, 30), Where - FVector(0, 0, 30), ECC_Pawn, FCollisionQueryParams(NAME_None, false, Visitor.Get()))) return;
	const int32 I = NextPrint++ % Prints.Num();
	bLeft = !bLeft;
	// The decal looks down; its height runs along the foot.
	const FVector Ahead = FVector::VectorPlaneProject(Visitor->GetActorForwardVector(), Floor.ImpactNormal).GetSafeNormal();
	Prints[I]->SetWorldLocationAndRotation(Floor.ImpactPoint, FRotationMatrix::MakeFromXZ(-Floor.ImpactNormal, -Ahead).Rotator());
	Prints[I]->DecalSize = FVector(6, 6.5, 15);
	Prints[I]->MarkRenderStateDirty();
	Prints[I]->SetVisibility(true);
	Inks[I]->SetScalarParameterValue(TEXT("Foot"), bLeft ? -1 : 1);
	Wet[I] = Soaked;
	Soaked *= .93f;
}

void UAlTraces::Tick(float Seconds)
{
	Super::Tick(Seconds);
	const APlayerController* Player = GetWorld()->GetFirstPlayerController();
	if (!Visitor.IsValid() && Player)
		if (AAlVisitor* V = Cast<AAlVisitor>(Player->GetPawn()))
		{
			Visitor = V;
			V->OnStep.AddUObject(this, &UAlTraces::Step);
		}
	if (Visitor.IsValid() && Visitor->IsSwimming()) Soaked = 1;
	// Prints dry from their edges inwards in most of a minute.
	for (int32 I = 0; I < Wet.Num(); ++I)
	{
		if (Wet[I] <= 0) continue;
		Wet[I] -= Seconds / 55;
		Inks[I]->SetScalarParameterValue(TEXT("Wet"), FMath::Max(0.f, Wet[I]));
		if (Wet[I] <= 0) Prints[I]->SetVisibility(false);
	}
}
