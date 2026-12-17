#include "AlImportCommandlet.h"
#include "AlImportShared.h"
#include "DistanceFieldAtlas.h"
#include "MeshCardBuild.h"

#include "AssetCompilingManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "Dom/JsonObject.h"
#include "Engine/StaticMesh.h"
#include "HAL/PlatformFileManager.h"
#include "Materials/MaterialInstanceConstant.h"
#include "MeshDescription.h"
#include "PhysicsEngine/BodySetup.h"
#include "StaticMeshAttributes.h"

using namespace AlImport;

namespace
{
#pragma pack(push, 1)
struct FWebVertex { FVector3f Position, Normal; uint8 R, G, B, A; FVector2f Uv[4]; };
#pragma pack(pop)
static_assert(sizeof(FWebVertex) == 60);

void Fill(UStaticMesh* Mesh, FMeshDescription&& Description, bool bNanite)
{
	Mesh->SetNumSourceModels(1);
	FMeshBuildSettings& Build = Mesh->GetSourceModel(0).BuildSettings;
	Build.bRecomputeNormals = Build.bRecomputeTangents = Build.bGenerateLightmapUVs = false;
	Build.bRemoveDegenerates = true;
	Build.MaxLumenMeshCards = 24; // a cell of a hall is seen from within, from every side
	Build.bUseFullPrecisionUVs = true;
	*Mesh->CreateMeshDescription(0) = MoveTemp(Description);
	UStaticMesh::FCommitMeshDescriptionParams Params;
	Params.bUseHashAsGuid = true;
	Mesh->CommitMeshDescription(0, Params);
	Mesh->ClearMeshDescription(0);
	FMeshNaniteSettings Nanite = Mesh->GetNaniteSettings();
	Nanite.bEnabled = bNanite;
	Mesh->SetNaniteSettings(Nanite);
	Mesh->SetLightingGuid();
}
}

void UAlImportCommandlet::ImportMeshes(const FString& Section, bool bOnlySolids)
{
	const TSharedPtr<FJsonObject> Json = LoadJson(Source / TEXT("meshes") / Section + TEXT(".json"));
	TUniquePtr<IFileHandle> File(FPlatformFileManager::Get().GetPlatformFile().OpenRead(*(Source / TEXT("meshes") / Section + TEXT(".bin"))));
	check(File);
	TArray<UStaticMesh*> Batch;
	int32 Done = 0;
	auto Flush = [&]
	{
		if (Batch.IsEmpty()) return;
		UStaticMesh::FBuildParameters Build;
		Build.bInSilent = true;
		UStaticMesh::BatchBuild(Batch, Build);
		FAssetCompilingManager::Get().FinishAllCompilation();
		// Lumen's view of each mesh is built behind its back; without it nothing bounces light.
		GDistanceFieldAsyncQueue->BlockUntilAllBuildsComplete();
		GCardRepresentationAsyncQueue->BlockUntilAllBuildsComplete();
		for (UStaticMesh* Mesh : Batch) Save(Mesh);
		Done += Batch.Num();
		Batch.Reset();
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		UE_LOG(LogAlImport, Display, TEXT("%s: %d meshes"), *Section, Done);
	};

	// Things that move were exported where they rest; this brings each back to its own pivot (column-major, web axes).
	TMap<int32, FMatrix44f> Pivots;
	const FString Web = Source / TEXT("capture/export") / Section / TEXT("section.json");
	if (FPaths::FileExists(Web))
	{
		const TSharedPtr<FJsonObject> Data = LoadJson(Web);
		const TArray<TSharedPtr<FJsonValue>>* List;
		if (Data->TryGetArrayField(TEXT("moving"), List))
			for (const TSharedPtr<FJsonValue>& V : *List)
			{
				const TArray<TSharedPtr<FJsonValue>>& M = V->AsObject()->GetArrayField(TEXT("inverse"));
				FMatrix44f Back;
				for (int32 K = 0; K < 16; ++K) Back.M[K / 4][K % 4] = float(M[K]->AsNumber());
				Pivots.Add(V->AsObject()->GetObjectField(TEXT("group"))->GetObjectField(TEXT("userData"))->GetIntegerField(TEXT("motionId")), Back);
			}
	}

	const bool bOnlyMoving = FParse::Param(FCommandLine::Get(), TEXT("moving"));
	FString Named;
	FParse::Value(FCommandLine::Get(), TEXT("named="), Named);
	// Lumen's rays do not see the holes between leaves and take each card for a board, so a tree would be a box without light.
	// Leaves stay out of them; the sun's shadow maps and the screen's own rays still have them.
	TSet<int32> Cut;
	// Not so in the two old baths, whose trees stand outside and keep the garden's sun off their windows.
	if (Section != TEXT("hall") && Section != TEXT("second")) for (const TSharedPtr<FJsonValue>& M : Json->GetArrayField(TEXT("materials")))
		if (M->AsObject()->GetNumberField(TEXT("cut")) > 0) Cut.Add(M->AsObject()->GetIntegerField(TEXT("id")));
	const bool bOnlyCut = FParse::Param(FCommandLine::Get(), TEXT("cut"));
	for (const TSharedPtr<FJsonValue>& Value : Json->GetArrayField(TEXT("meshes")))
	{
		if (!Named.IsEmpty() && !Value->AsObject()->GetStringField(TEXT("name")).Contains(Named)) continue;
		if (bOnlySolids || (bOnlyMoving && Value->AsObject()->GetIntegerField(TEXT("row")) == 0 && !Value->AsObject()->GetBoolField(TEXT("translucent")))) continue;
		const TSharedPtr<FJsonObject> D = Value->AsObject();
		if (bOnlyCut && !D->GetArrayField(TEXT("sections")).ContainsByPredicate([&](const TSharedPtr<FJsonValue>& S) { return Cut.Contains(int32(S->AsArray()[0]->AsNumber())); })) continue;
		const int32 NumVerts = D->GetIntegerField(TEXT("verts")), NumIndices = D->GetIntegerField(TEXT("indices"));
		TArray<FWebVertex> V;
		V.SetNumUninitialized(NumVerts);
		TArray<uint32> I;
		I.SetNumUninitialized(NumIndices);
		File->Seek(int64(D->GetNumberField(TEXT("vOffset"))));
		File->Read(reinterpret_cast<uint8*>(V.GetData()), V.NumBytes());
		File->Seek(int64(D->GetNumberField(TEXT("iOffset"))));
		File->Read(reinterpret_cast<uint8*>(I.GetData()), I.NumBytes());

		if (const FMatrix44f* Back = Pivots.Find(D->GetIntegerField(TEXT("row"))))
			for (FWebVertex& W : V)
			{
				const FVector4f P = Back->TransformPosition(FVector3f(W.Position.X, W.Position.Z, W.Position.Y) / 100), N = Back->TransformVector(FVector3f(W.Normal.X, W.Normal.Z, W.Normal.Y));
				W.Position = FVector3f(P.X, P.Z, P.Y) * 100;
				W.Normal = FVector3f(N.X, N.Z, N.Y);
			}

		FMeshDescription Description;
		FStaticMeshAttributes Attributes(Description);
		Attributes.Register();
		auto Positions = Attributes.GetVertexPositions();
		auto Normals = Attributes.GetVertexInstanceNormals();
		auto Tangents = Attributes.GetVertexInstanceTangents();
		auto Signs = Attributes.GetVertexInstanceBinormalSigns();
		auto Colors = Attributes.GetVertexInstanceColors();
		auto Uvs = Attributes.GetVertexInstanceUVs();
		Uvs.SetNumChannels(4);
		Description.ReserveNewVertices(NumVerts);
		Description.ReserveNewVertexInstances(NumVerts);
		Description.ReserveNewTriangles(NumIndices / 3);
		for (const FWebVertex& W : V)
		{
			const FVertexID Id = Description.CreateVertex();
			Positions[Id] = W.Position;
			const FVertexInstanceID In = Description.CreateVertexInstance(Id);
			const FVector3f N = W.Normal.GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector);
			Normals[In] = N;
			Tangents[In] = FVector3f::CrossProduct(FMath::Abs(N.Z) > .9f ? FVector3f::ForwardVector : FVector3f::UpVector, N).GetSafeNormal();
			Signs[In] = 1;
			// The builder encodes colours to sRGB: hand it the linear value that encodes to the byte we mean.
			Colors[In] = FVector4f(FLinearColor(FColor(W.R, W.G, W.B, W.A)));
			for (int32 Uv = 0; Uv < 4; ++Uv) Uvs.Set(In, Uv, W.Uv[Uv]);
		}
		UStaticMesh* Mesh = Make<UStaticMesh>(FString::Printf(TEXT("%s/Meshes/%s/SM_%s"), Home, *Section, *D->GetStringField(TEXT("name"))));
		Mesh->PreEditChange(nullptr);
		Mesh->GetStaticMaterials().Reset();
		Mesh->GetSectionInfoMap().Clear();
		for (const TSharedPtr<FJsonValue>& S : D->GetArrayField(TEXT("sections")))
		{
			const TArray<TSharedPtr<FJsonValue>>& Part = S->AsArray();
			const int32 Id = int32(Part[0]->AsNumber()), Start = int32(Part[1]->AsNumber()), Num = int32(Part[2]->AsNumber());
			const FName Slot(*FString::Printf(TEXT("M%03d"), Id));
			const FPolygonGroupID Group = Description.CreatePolygonGroup();
			Attributes.GetPolygonGroupMaterialSlotNames()[Group] = Slot;
			UMaterialInterface* Material = Load<UMaterialInstanceConstant>(FString::Printf(TEXT("%s/Materials/%s/MI_%s_%03d"), Home, *Section, *Section, Id));
			Mesh->GetStaticMaterials().Add(FStaticMaterial(Material, Slot, Slot));
			// Lumen's cards take in only the triangles of listed sections.
			const int32 Index = Mesh->GetStaticMaterials().Num() - 1;
			FMeshSectionInfo Info(Index);
			Info.bVisibleInRayTracing = !Cut.Contains(Id);
			Mesh->GetSectionInfoMap().Set(0, Index, Info);
			Mesh->GetOriginalSectionInfoMap().Set(0, Index, Info);
			for (int32 T = Start; T < Start + Num; T += 3)
			{
				if (I[T] == I[T + 1] || I[T + 1] == I[T + 2] || I[T] == I[T + 2]) continue;
				const FVertexInstanceID Corners[3] = { FVertexInstanceID(I[T]), FVertexInstanceID(I[T + 1]), FVertexInstanceID(I[T + 2]) };
				Description.CreateTriangle(Group, Corners);
			}
		}
		// Cloth becomes a skeletal mesh (ImportCloth), which Nanite does not draw.
		Fill(Mesh, MoveTemp(Description), !D->GetBoolField(TEXT("translucent")) && !D->HasField(TEXT("cloth")));
		Mesh->CreateBodySetup();
		UBodySetup* Body = Mesh->GetBodySetup();
		Body->CollisionTraceFlag = CTF_UseSimpleAsComplex;
		if (D->GetIntegerField(TEXT("row")) > 0)
		{
			// Things that move carry a box for the hand and the water to push against.
			FBox3f Box(ForceInit);
			for (const FWebVertex& W : V) Box += W.Position;
			FKBoxElem Element(FMath::Max(1.f, Box.GetSize().X), FMath::Max(1.f, Box.GetSize().Y), FMath::Max(1.f, Box.GetSize().Z));
			Element.Center = FVector(Box.GetCenter());
			Body->AggGeom.EmptyElements();
			Body->AggGeom.BoxElems.Add(Element);
		}
		Batch.Add(Mesh);
		if (Batch.Num() >= 96) Flush();
	}
	Flush();

	// What you walk on and bump into, invisible, one piece per 12 m.
	for (const TSharedPtr<FJsonValue>& Value : Json->GetArrayField(TEXT("solids")))
	{
		if (bOnlyMoving || !Named.IsEmpty()) break;
		const TSharedPtr<FJsonObject> D = Value->AsObject();
		const int32 Num = D->GetIntegerField(TEXT("verts"));
		TArray<FVector3f> P;
		P.SetNumUninitialized(Num);
		File->Seek(int64(D->GetNumberField(TEXT("offset"))));
		File->Read(reinterpret_cast<uint8*>(P.GetData()), P.NumBytes());
		FMeshDescription Description;
		FStaticMeshAttributes Attributes(Description);
		Attributes.Register();
		auto Positions = Attributes.GetVertexPositions();
		TMap<FVector3f, FVertexID> Welded;
		const FPolygonGroupID Group = Description.CreatePolygonGroup();
		auto Corner = [&](const FVector3f& W)
		{
			const FVector3f U(W.X * 100, W.Z * 100, W.Y * 100);
			if (const FVertexID* Found = Welded.Find(U)) return *Found;
			const FVertexID Id = Description.CreateVertex();
			Positions[Id] = U;
			Welded.Add(U, Id);
			return Id;
		};
		for (int32 T = 0; T + 2 < Num; T += 3)
		{
			const FVertexID A = Corner(P[T]), B = Corner(P[T + 1]), C = Corner(P[T + 2]);
			if (A == B || B == C || A == C) continue;
			const FVertexInstanceID In[3] = { Description.CreateVertexInstance(A), Description.CreateVertexInstance(B), Description.CreateVertexInstance(C) };
			const FVector3f N = FVector3f::CrossProduct(Positions[B] - Positions[A], Positions[C] - Positions[A]).GetSafeNormal(UE_SMALL_NUMBER, FVector3f::UpVector);
			for (FVertexInstanceID Id : In)
			{
				Attributes.GetVertexInstanceNormals()[Id] = N;
				Attributes.GetVertexInstanceTangents()[Id] = FVector3f::CrossProduct(FMath::Abs(N.Z) > .9f ? FVector3f::ForwardVector : FVector3f::UpVector, N).GetSafeNormal();
			}
			Description.CreateTriangle(Group, In);
		}
		if (!Description.Triangles().Num()) continue;
		UStaticMesh* Mesh = Make<UStaticMesh>(FString::Printf(TEXT("%s/Collision/%s/SM_%s"), Home, *Section, *D->GetStringField(TEXT("name"))));
		Mesh->PreEditChange(nullptr);
		Mesh->GetStaticMaterials().Reset();
		Mesh->GetStaticMaterials().Add(FStaticMaterial(nullptr, TEXT("Solid"), TEXT("Solid")));
		Attributes.GetPolygonGroupMaterialSlotNames()[Group] = TEXT("Solid");
		Fill(Mesh, MoveTemp(Description), false);
		Mesh->bSupportRayTracing = false;
		Mesh->bGenerateMeshDistanceField = false;
		Mesh->CreateBodySetup();
		Mesh->GetBodySetup()->CollisionTraceFlag = CTF_UseComplexAsSimple;
		Batch.Add(Mesh);
		if (Batch.Num() >= 96) Flush();
	}
	Flush();
}
