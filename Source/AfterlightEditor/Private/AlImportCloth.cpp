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
/** What each kind of panel is made of and how it hangs. */
struct FFabric
{
	const TCHAR* Name;  // a hall panel's name starts with it; a Marées panel (part_nameN) contains _name
	float Reach;        // cm the freest vertex may stray from where the web drew it
	int32 MaxVertices;  // simulated points: as many as the panel shows folds
	float Density;      // kg/m²: cotton .2, plastic film .05, a wet bath towel .45
	float Bending;      // film is stiffer than cotton
	float WindScale;    // the hall's fabric hangs indoors, out of the sea wind
	bool bSolid = false; // modelled with two faces, welded into one sheet, and held along a narrow band (a peg, a fold)
	bool bChaos = false; // solved by Chaos Cloth: a towel folded over a rail or a lounger, two layers of one sheet a
	                     // hand apart, which NeDO's network (trained on single hanging sheets) cannot hold still
};
// Les Marées' items swing at most about 30° about their line: their weight is the depth below it over the span.
// A name with a leading _ is found anywhere in a Marées panel's name (part_nameN), any other at a panel's start.
const FFabric Fabrics[] = {
	{ TEXT("towel"), 45, 400, .2f, .001f, .25f }, // a towel keeps all its own points
	{ TEXT("divider"), 60, 300, .2f, .001f, .25f },
	{ TEXT("bench"), 20, 300, .2f, .001f, .25f },
	{ TEXT("flag"), 30, 70, .2f, .001f, .25f },
	{ TEXT("carrier"), 10, 120, .05f, .004f, .25f },
	{ TEXT("tie"), 8, 40, .05f, .004f, .25f }, // a bag's tie, a hand's width, needs few
	{ TEXT("laundry"), 15, 300, .05f, .004f, .25f }, // the bin liners
	{ TEXT("rubbish"), 15, 300, .05f, .004f, .25f },
	{ TEXT("scraps"), 15, 300, .05f, .004f, .25f },
	{ TEXT("_beachtowel"), 54, 600, .2f, .001f, 1, true, true },
	{ TEXT("_lingerie"), 42, 80, .15f, .001f, 1, true },
	{ TEXT("_lost"), 23, 100, .2f, .001f, 1, true },
	{ TEXT("_garment"), 57, 120, .3f, .002f, 1, true },
	{ TEXT("_pennants"), 25, 80, .2f, .001f, 1, true },
	// La Nocturne's drapes hang indoors and stay near the shape drawn, as in the web: they sway a few centimetres and
	// part for a passing swimmer (the visitor's bodies are lent).
	{ TEXT("flipper_drape"), 12, 120, .2f, .001f, .25f, true }, // the pinball machine's strips
	{ TEXT("detritus_drape"), 15, 150, .3f, .002f, .25f, true }, // slung between two holds
	{ TEXT("diner_drape"), 10, 150, .2f, .001f, .25f, true },
};

const FFabric& FabricOf(const FString& Panel)
{
	// Les Marées' item first: its part may begin like a hall panel (laundry_lingerie is no bin liner).
	for (const FFabric& F : Fabrics) if (F.Name[0] == TEXT('_') && Panel.Contains(F.Name)) return F;
	for (const FFabric& F : Fabrics) if (F.Name[0] != TEXT('_') && Panel.StartsWith(F.Name)) return F;
	UE_LOG(LogAlImport, Warning, TEXT("%s: no fabric of that name; hung as a bin liner"), *Panel);
	return Fabrics[6];
}
}

void UAlImportCommandlet::ImportCloth(const FString& Section)
{
	const TSharedPtr<FJsonObject> Json = LoadJson(Source / TEXT("meshes") / Section + TEXT(".json"));
	TUniquePtr<IFileHandle> File(FPlatformFileManager::Get().GetPlatformFile().OpenRead(*(Source / TEXT("meshes") / Section + TEXT(".bin"))));
	check(File);

	// One skeleton, one bone, for every panel.
	USkeleton* Skeleton = nullptr;
	int32 Made = 0, Simulated = 0, ByChaos = 0;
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
		const FFabric& Fabric = FabricOf(Panel);
		Cloth.MaxVertices = Fabric.MaxVertices;
		if (Fabric.bSolid)
			Cloth.Thickness = .6f; // terry and drapes are modelled with two faces: one sheet of cloth
		else
			Cloth.MinEdgeLength = 0; // the hall's panels are drawn as even sheets, and kept as they are
		const float Far = Fabric.Reach;
		// In Les Marées a piece is held only along a narrow band (its peg, its fold over a rail), which a simulation
		// point a few centimetres off would miss: a point takes the least weight of the drawn ones within 3 cm.
		const float Catch = Fabric.bSolid ? 3.f : 0.f;
		Cloth.MaxDistanceAt = [&Drawn, &Weights, Far, Catch](const FVector3f& Rest)
		{
			// The weight of the nearest drawn vertex, or the least one within Catch.
			int32 Best = 0;
			float BestSq = TNumericLimits<float>::Max(), Least = 1;
			for (int32 V = 0; V < Drawn.Num(); ++V)
			{
				const float Sq = FVector3f::DistSquared(Drawn[V], Rest);
				if (Sq < BestSq) { BestSq = Sq; Best = V; }
				if (Sq < Catch * Catch) Least = FMath::Min(Least, Weights[V]);
			}
			return FMath::Min(Least, Weights[Best]) * Far;
		};
		UClothingAssetCommon* const Asset = NeDOCloth::Make(Mesh, Cloth, TEXT("Cloth_") + Panel);
		if (Asset)
		{
			UNeDOClothConfig* const Config = Asset->GetClothConfig<UNeDOClothConfig>();
			Config->SleepDistance = 1500;
			Config->WindScale = Fabric.WindScale;
			Config->Density = Fabric.Density;
			Config->BendingStiffness = Fabric.Bending;
			Config->bEnabled = !Fabric.bChaos;
			Asset->PostEditChange();
			Mesh->PostEditChange();
			TArray<UClothingAssetBase*> InUse;
			Mesh->GetClothingAssetsInUse(InUse);
			if (InUse.Contains(Asset)) ++(Fabric.bChaos ? ByChaos : Simulated);
			else UE_LOG(LogAlImport, Warning, TEXT("%s: its cloth is not bound after the rebuild"), *Name);
		}
		Save(Mesh);
	}
	UE_LOG(LogAlImport, Display, TEXT("%s: %d cloth meshes, %d with NeDO cloth, %d with Chaos"), *Section, Made, Simulated, ByChaos);
}
