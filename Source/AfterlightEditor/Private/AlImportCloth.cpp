// The fabric that moves, made into cloth for NeDO (the unreal-nedo plugin): each panel the converter split out is a
// static mesh first, then a skeletal mesh with one bone, its section bound to clothing data whose Max Distance comes
// from the web build's weights (0 where the panel holds on, 1 where it swings freely).

#include "AlImportCommandlet.h"
#include "AlImportShared.h"

#include "ClothingAsset.h"
#include "Dom/JsonObject.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/StaticMesh.h"
#include "HAL/PlatformFileManager.h"
#include "NeDOClothBuilder.h"
#include "NeDOClothConfig.h"
#include "PhysicsEngine/AggregateGeom.h"
#include "PhysicsEngine/PhysicsAsset.h"
#include "StaticToSkeletalMeshConverter.h"
#include "Animation/Skeleton.h"

using namespace AlImport;

namespace
{
/** How far (cm) a panel's freest vertex may stray from where the web drew it, by kind. */
float Reach(const FString& Panel)
{
	if (Panel.StartsWith(TEXT("towel"))) return 45;
	if (Panel == TEXT("divider")) return 60;
	if (Panel.StartsWith(TEXT("bench"))) return 20;
	if (Panel.StartsWith(TEXT("flag"))) return 30;
	if (Panel.StartsWith(TEXT("carrier"))) return 10;
	if (Panel.StartsWith(TEXT("tie"))) return 8;
	return 15; // the bin liners
}
}

void UAlImportCommandlet::ImportCloth(const FString& Section)
{
	const TSharedPtr<FJsonObject> Json = LoadJson(Source / TEXT("meshes") / Section + TEXT(".json"));
	TUniquePtr<IFileHandle> File(FPlatformFileManager::Get().GetPlatformFile().OpenRead(*(Source / TEXT("meshes") / Section + TEXT(".bin"))));
	check(File);

	// One skeleton, one bone, for every panel.
	USkeleton* Skeleton = nullptr;
	int32 Made = 0, Simulated = 0;
	for (const TSharedPtr<FJsonValue>& Value : Json->GetArrayField(TEXT("meshes")))
	{
		const TSharedPtr<FJsonObject> D = Value->AsObject();
		FString Panel;
		if (!D->TryGetStringField(TEXT("cloth"), Panel)) continue;
		const FString Name = D->GetStringField(TEXT("name"));
		UStaticMesh* const Static = Load<UStaticMesh>(FString::Printf(TEXT("%s/Meshes/%s/SM_%s"), Home, *Section, *Name));
		if (!Static) { UE_LOG(LogAlImport, Warning, TEXT("%s: no static mesh to make cloth of"), *Name); continue; }

		// Where each drawn vertex is and how freely it swings.
		const int32 NumVerts = D->GetIntegerField(TEXT("verts"));
		TArray<float> Weights;
		Weights.SetNumUninitialized(NumVerts);
		File->Seek(int64(D->GetNumberField(TEXT("wOffset"))));
		File->Read(reinterpret_cast<uint8*>(Weights.GetData()), Weights.NumBytes());
		TArray<uint8> Raw;
		Raw.SetNumUninitialized(NumVerts * 60);
		File->Seek(int64(D->GetNumberField(TEXT("vOffset"))));
		File->Read(Raw.GetData(), Raw.Num());
		TArray<FVector3f> Drawn;
		Drawn.SetNumUninitialized(NumVerts);
		for (int32 V = 0; V < NumVerts; ++V) FMemory::Memcpy(&Drawn[V], Raw.GetData() + V * 60, sizeof(FVector3f));

		if (!Skeleton)
		{
			Skeleton = Make<USkeleton>(FString::Printf(TEXT("%s/Cloth/SKEL_Cloth"), Home));
			if (Skeleton->GetReferenceSkeleton().GetNum() == 0) FStaticToSkeletalMeshConverter::InitializeSkeletonFromStaticMesh(Skeleton, Static, FVector::ZeroVector);
			Save(Skeleton);
		}

		const FString Path = FString::Printf(TEXT("%s/Cloth/%s/SK_%s"), Home, *Section, *Name);
		UPackage* const Package = CreatePackage(*Path);
		Package->FullyLoad();
		// A mesh made again starts clean: its old clothing and bodies go.
		for (const FString Old : { FPackageName::GetShortName(Path), FPackageName::GetShortName(Path) + TEXT("_Bodies") })
			if (UObject* Found = StaticFindObject(UObject::StaticClass(), Package, *Old))
				Found->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional);
		USkeletalMesh* const Mesh = NewObject<USkeletalMesh>(Package, *FPackageName::GetShortName(Path), RF_Public | RF_Standalone);
		if (!FStaticToSkeletalMeshConverter::InitializeSkeletalMeshFromStaticMesh(Mesh, Static, Skeleton->GetReferenceSkeleton(), Skeleton->GetReferenceSkeleton().GetBoneName(0)))
		{
			UE_LOG(LogAlImport, Warning, TEXT("%s: could not be made a skeletal mesh"), *Name);
			continue;
		}
		Mesh->SetSkeleton(Skeleton);
		Mesh->PostEditChange();
		++Made;

		// What it rests on: a bench under its cloth, the floor under a bag.
		FBox3f Held(ForceInit);
		for (int32 V = 0; V < NumVerts; ++V) if (Weights[V] <= 0) Held += Drawn[V];
		FKAggregateGeom Shapes;
		if (Held.IsValid && Panel.StartsWith(TEXT("bench")))
		{
			FKBoxElem Box(Held.GetSize().X - 2, Held.GetSize().Y - 2, 44);
			Box.Center = FVector(Held.GetCenter().X, Held.GetCenter().Y, Held.Min.Z - 23);
			Shapes.BoxElems.Add(Box);
		}
		else if (Held.IsValid && Panel.StartsWith(TEXT("carrier")))
		{
			FKBoxElem Box(Held.GetSize().X + 120, Held.GetSize().Y + 120, 20);
			Box.Center = FVector(Held.GetCenter().X, Held.GetCenter().Y, Held.Min.Z - 10.5);
			Shapes.BoxElems.Add(Box);
		}

		NeDOCloth::FSource Cloth;
		Cloth.Bodies = Shapes.GetElementCount() ? NeDOCloth::MakeBodies(Mesh, Shapes) : nullptr;
		// As many simulated points as the panel shows folds: a towel keeps all its own; a bag's tie, a hand's width, needs few.
		Cloth.MaxVertices = Panel.StartsWith(TEXT("towel")) ? 400 : Panel.StartsWith(TEXT("tie")) ? 40 : Panel.StartsWith(TEXT("flag")) ? 70 : Panel.StartsWith(TEXT("carrier")) ? 120 : 300;
		const float Far = Reach(Panel);
		Cloth.MaxDistanceAt = [&Drawn, &Weights, Far](const FVector3f& Rest)
		{
			// The weight of the nearest drawn vertex.
			int32 Best = 0;
			float BestSq = TNumericLimits<float>::Max();
			for (int32 V = 0; V < Drawn.Num(); ++V)
			{
				const float Sq = FVector3f::DistSquared(Drawn[V], Rest);
				if (Sq < BestSq) { BestSq = Sq; Best = V; }
			}
			return Weights[Best] * Far;
		};
		UClothingAssetCommon* const Asset = NeDOCloth::Make(Mesh, Cloth, TEXT("Cloth_") + Panel);
		if (Asset)
		{
			UNeDOClothConfig* const Config = Asset->GetClothConfig<UNeDOClothConfig>();
			Config->SleepDistance = 1500;
			// Plastic film is lighter and stiffer than cotton; the rest is cotton.
			if (Panel.StartsWith(TEXT("carrier")) || Panel.StartsWith(TEXT("tie")) || Panel == TEXT("laundry") || Panel == TEXT("rubbish") || Panel == TEXT("scraps"))
			{
				Config->Density = .05f;
				Config->BendingStiffness = .004f;
			}
			Asset->PostEditChange();
			Mesh->PostEditChange();
			TArray<UClothingAssetBase*> InUse;
			Mesh->GetClothingAssetsInUse(InUse);
			if (InUse.Contains(Asset)) ++Simulated;
			else UE_LOG(LogAlImport, Warning, TEXT("%s: its cloth is not bound after the rebuild"), *Name);
		}
		Save(Mesh);
	}
	UE_LOG(LogAlImport, Display, TEXT("%s: %d cloth meshes, %d with NeDO cloth"), *Section, Made, Simulated);
}
