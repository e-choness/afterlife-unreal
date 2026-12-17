#include "AlImportCommandlet.h"
#include "AlImportShared.h"

#include "AlLimits.h"
#include "AlMover.h"
#include "AlPool.h"
#include "AlSky.h"
#include "AlUse.h"
#include "Components/BoxComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Curves/CurveFloat.h"
#include "Dom/JsonObject.h"
#include "Components/RectLightComponent.h"
#include "Engine/PointLight.h"
#include "Engine/RectLight.h"
#include "Engine/SpotLight.h"
#include "Engine/StaticMesh.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/WindDirectionalSource.h"
#include "Components/WindDirectionalSourceComponent.h"
#include "Animation/SkeletalMeshActor.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Factories/WorldFactory.h"
#include "GameFramework/PlayerStart.h"
#include "HAL/FileManager.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Materials/MaterialParameterCollection.h"

using namespace AlImport;

namespace
{
FVector Numbers(const TSharedPtr<FJsonObject>& J, const TCHAR* Name)
{
	const TArray<TSharedPtr<FJsonValue>>& V = J->GetArrayField(Name);
	return FVector(V[0]->AsNumber(), V[1]->AsNumber(), V[2]->AsNumber());
}
/** A direction of the web build in Unreal's axes. */
FVector Turn(const FVector& V) { return FVector(V.X, V.Z, V.Y); }

/** A column-major matrix of the web build. */
FTransform Pose(const TArray<TSharedPtr<FJsonValue>>& M)
{
	auto At = [&](int32 I) { return M[I]->AsNumber(); };
	const FVector X = Turn(FVector(At(0), At(1), At(2))), Y = Turn(FVector(At(8), At(9), At(10))), Z = Turn(FVector(At(4), At(5), At(6)));
	return FTransform(FMatrix(X, Y, Z, Place(At(12), At(13), At(14))));
}

struct FBuilder
{
	UWorld* W;
	template <class T> T* Spawn(const FTransform& Where, const FString& Label, const FString& Folder)
	{
		FActorSpawnParameters P;
		P.ObjectFlags = RF_Transactional;
		T* A = W->SpawnActor<T>(T::StaticClass(), Where, P);
		A->SetActorLabel(Label, false);
		A->SetFolderPath(FName(Folder));
		return A;
	}

	/** A lamp, in candela, as the web build's light adds up: what a white wall a metre away sends back, times pi. */
	ULocalLightComponent* Lamp(const FVector& At, FLinearColor Candela, double Radius, double Length, const FVector& Axis, double Cone, const FString& Section, const FString& Label)
	{
		const float Power = Candela.GetMax();
		if (Power <= 1e-4f) return nullptr;
		const FTransform Where(Cone > 0 || Length > 0 ? Axis.Rotation() : FRotator::ZeroRotator, At);
		ULocalLightComponent* L;
		AActor* Owner;
		if (Cone > 0)
		{
			ASpotLight* A = Spawn<ASpotLight>(Where, Label, Section / TEXT("Lights"));
			Owner = A;
			USpotLightComponent* S = A->SpotLightComponent;
			S->SetOuterConeAngle(Cone);
			S->SetInnerConeAngle(Cone * .45);
			S->SetSourceRadius(Radius);
			L = S;
		}
		else
		{
			APointLight* A = Spawn<APointLight>(Where, Label, Section / TEXT("Lights"));
			Owner = A;
			A->PointLightComponent->SetSourceRadius(Radius);
			A->PointLightComponent->SetSourceLength(Length);
			L = A->PointLightComponent;
		}
		L->SetMobility(EComponentMobility::Movable);
		L->SetIntensityUnits(ELightUnits::Candelas);
		L->SetIntensity(Power);
		L->SetLightColor(Candela / Power);
		L->SetAttenuationRadius(FMath::Clamp(FMath::Sqrt(Power / .004) * 100, 250., 2600.));
		L->SetCastShadows(true);
		// A lamp's own shade and glass do not block it.
		L->SetAffectTranslucentLighting(true);
		Owner->Tags.Add(FName(Section.Contains(TEXT("/")) ? Section : Section / TEXT("lamps")));
		Owner->Tags.Add(FName(Section.Contains(TEXT("/")) ? *FPaths::GetPath(Section) : *Section)); // for its switch
		return L;
	}
};
}

void UAlImportCommandlet::BuildLevel()
{
	const FString Path = TEXT("/Game/Maps/Afterlight");
	IFileManager::Get().Delete(*FPackageName::LongPackageNameToFilename(Path, TEXT(".umap")));
	UPackage* Package = CreatePackage(*Path);
	UWorldFactory* Factory = NewObject<UWorldFactory>();
	Factory->WorldType = EWorldType::Inactive;
	UWorld* W = CastChecked<UWorld>(Factory->FactoryCreateNew(UWorld::StaticClass(), Package, TEXT("Afterlight"), RF_Public | RF_Standalone, nullptr, GWarn));
	FBuilder B{ W };

	// Light, weather, lens.
	AAlSky* Sky = B.Spawn<AAlSky>(FTransform::Identity, TEXT("Sky"), TEXT("World"));
	// The sea wind, along the axis Les Marées' shader swings its towels and pennants by (+x, -z on the web's plan); the
	// cloth reads its speed (m/s) and gusts, the hall's fabric a quarter of it, as a draught through the broken glass.
	{
		AWindDirectionalSource* Sea = B.Spawn<AWindDirectionalSource>(FTransform(FRotator(0, FMath::RadiansToDegrees(FMath::Atan2(-.281799, .95947)), 0), FVector(0, 0, 400)), TEXT("Sea wind"), TEXT("World"));
		UWindDirectionalSourceComponent* const Wind = Sea->GetComponent();
		Wind->SetSpeed(1.2f);
		Wind->SetStrength(.1f);
		Wind->SetMinimumGustAmount(.1f);
		Wind->SetMaximumGustAmount(1.f);
	}
	Sky->Lens = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Afterlight/Materials/M_Lens.M_Lens"));
	Sky->Depths = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Afterlight/Materials/M_Depths.M_Depths"));
	Sky->Iris = Load<UCurveFloat>(FString(Home) + TEXT("/World/C_Iris"));
	Sky->World = Load<UMaterialParameterCollection>(FString(Home) + TEXT("/World/MPC_World"));
	Sky->Dome->SetStaticMesh(LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/EngineSky/SM_SkySphere.SM_SkySphere")));
	Sky->Dome->SetMaterial(0, LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Afterlight/Materials/M_Sky.M_Sky")));
	Sky->Rain->SetStaticMesh(Load<UStaticMesh>(FString(Home) + TEXT("/World/SM_Rain")));
	Sky->Pane = LoadObject<UMaterialInterface>(nullptr, TEXT("/Game/Afterlight/Materials/M_Pane.M_Pane"));
	Sky->RerunConstructionScripts();

	// Water: name, look, x0 z0 x1 z1, top, bottom (web metres), absorption.
	struct FWater { const TCHAR* Name; const TCHAR* Look; double X0, Z0, X1, Z1, Top, Bottom; FLinearColor Absorb; bool bWaves; };
	const FWater Waters[] = {
		{ TEXT("Grand bassin"), TEXT("Pool"), -11, -90, 5, -64, -.13, -2.72, FLinearColor(.227f, .063f, .03f), false },
		{ TEXT("Iris"), TEXT("Iris"), 15.5, -51.5, 25.5, -37.5, -.13, -1.55, FLinearColor(.354f, .234f, .259f), false },
		{ TEXT("Pataugeoire"), TEXT("Pool"), 16, -82, 25, -70, -.13, -.38, FLinearColor(.227f, .063f, .03f), false },
		{ TEXT("Pediluve"), TEXT("Pool"), -4, -57.8, -1, -55, -.03, -.125, FLinearColor(.227f, .063f, .03f), false },
		{ TEXT("Theatre d'eau"), TEXT("Tank"), -8, -154, 8, -134.24, -.13, -5.03, FLinearColor(.21f, .085f, .078f), false },
		{ TEXT("Bassin a vagues"), TEXT("Waves"), 13, -214, 45, -177.4, -.06, -2.9, FLinearColor(.632f, .276f, .317f), true },
		{ TEXT("La Nocturne"), TEXT("Night"), 22.75, -272.5, 35.25, -247.5, -.14, -3.1, FLinearColor(.243f, .176f, .192f), false },
		{ TEXT("Fond du grand bassin"), TEXT("Black"), -11.5, -12.5, -1.5, -5.94, -2.64, -2.8, FLinearColor(6, 5, 5.5f), false } };
	for (const FWater& P : Waters)
	{
		const FVector Lo = Place(P.X0, P.Bottom, P.Z0), Hi = Place(P.X1, P.Top, P.Z1), Mid = (Lo + Hi) / 2;
		AAlPool* Pool = B.Spawn<AAlPool>(FTransform(FRotator::ZeroRotator, FVector(Mid.X, Mid.Y, Hi.Z), FVector(P.X1 - P.X0, P.Z1 - P.Z0, 1)), P.Name, TEXT("World/Water"));
		Pool->Plan = FBox2D(FVector2D(Lo), FVector2D(Hi));
		Pool->Top = float(Hi.Z);
		Pool->Bottom = float(Lo.Z);
		Pool->Absorption = P.Absorb;
		Pool->bWaves = P.bWaves;
		Pool->Surface->SetStaticMesh(Load<UStaticMesh>(FString(Home) + (P.bWaves ? TEXT("/World/SM_Waves") : TEXT("/World/SM_Water"))));
		Pool->Surface->SetMaterial(0, Load<UMaterialInstanceConstant>(FString::Printf(TEXT("%s/Materials/Water/MI_%s"), Home, P.Look)));
	}

	int32 Pieces = 0, Lamps = 0, Movers = 0, Missing = 0;
	TMap<int32, AAlMover*> Floats; // the second hall's toys, some of which are copied into other pools
	AAlLimits* Limits = B.Spawn<AAlLimits>(FTransform::Identity, TEXT("Limits"), TEXT("World"));
	for (const TCHAR* Section : Sections)
	{
		const FString Name = Section;
		const TSharedPtr<FJsonObject> Json = LoadJson(Source / TEXT("meshes") / Name + TEXT(".json"));
		const FString Web = Source / TEXT("capture/export") / Name / TEXT("section.json");
		TMap<int32, AAlMover*> Rows;
		TMap<int32, TSharedPtr<FJsonObject>> Moving;
		if (FPaths::FileExists(Web))
		{
			const TSharedPtr<FJsonObject> Data = LoadJson(Web);
			const TArray<TSharedPtr<FJsonValue>>* List;
			if (Data->TryGetArrayField(TEXT("moving"), List))
				for (const TSharedPtr<FJsonValue>& V : *List)
				{
					const TSharedPtr<FJsonObject> Group = V->AsObject()->GetObjectField(TEXT("group"));
					Moving.Add(Group->GetObjectField(TEXT("userData"))->GetIntegerField(TEXT("motionId")), Group);
				}
			if (Data->TryGetArrayField(TEXT("blockers"), List))
				for (const TSharedPtr<FJsonValue>& V : *List)
				{
					const TSharedPtr<FJsonObject> O = V->AsObject();
					double Turned = 0, Low = -.2, High = 3;
					O->TryGetNumberField(TEXT("rotationY"), Turned);
					O->TryGetNumberField(TEXT("minY"), Low);
					O->TryGetNumberField(TEXT("maxY"), High);
					FAlLimit& L = Limits->Boxes.AddDefaulted_GetRef();
					L.Place = FTransform(FRotator(0, -FMath::RadiansToDegrees(Turned), 0), Place(O->GetNumberField(TEXT("x")), (Low + High) / 2, O->GetNumberField(TEXT("z"))));
					L.Half = FVector(O->GetNumberField(TEXT("width")), O->GetNumberField(TEXT("depth")), FMath::Max(.02, High - Low)) * 50;
				}
		}

		static const TSet<FString> Far = { TEXT("yard"), TEXT("gardens"), TEXT("east"), TEXT("outside"), TEXT("horizon"), TEXT("hotel") };
		for (const TSharedPtr<FJsonValue>& V : Json->GetArrayField(TEXT("meshes")))
		{
			const TSharedPtr<FJsonObject> D = V->AsObject();
			const FString MeshName = D->GetStringField(TEXT("name")), Part = D->HasTypedField<EJson::String>(TEXT("part")) ? D->GetStringField(TEXT("part")) : FString(TEXT("misc"));
			if (D->HasField(TEXT("cloth")))
			{
				// Fabric that moves: NeDO's cloth on a skeletal mesh (ImportCloth).
				if (USkeletalMesh* Cloth = Load<USkeletalMesh>(FString::Printf(TEXT("%s/Cloth/%s/SK_%s"), Home, Section, *MeshName)))
				{
					const FVector At = Numbers(D, TEXT("origin"));
					ASkeletalMeshActor* A = B.Spawn<ASkeletalMeshActor>(FTransform(Place(At.X, At.Y, At.Z)), MeshName, Name / TEXT("Cloth"));
					USkeletalMeshComponent* C = A->GetSkeletalMeshComponent();
					C->UnregisterComponent(); // the commandlet's world has no scene to draw a skeletal mesh in; the saved level registers it on load
					C->SetSkeletalMesh(Cloth);
					C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
					C->SetGenerateOverlapEvents(false);
					C->SetCanEverAffectNavigation(false);
					C->bCastHiddenShadow = true;
					A->Tags.Add(FName(Name / Part));
					A->Tags.Add(TEXT("cloth"));
					++Pieces;
					continue;
				}
			}
			UStaticMesh* Mesh = Load<UStaticMesh>(FString::Printf(TEXT("%s/Meshes/%s/SM_%s"), Home, Section, *MeshName));
			if (!Mesh) { ++Missing; continue; }
			const bool bClear = D->GetBoolField(TEXT("translucent"));
			const int32 Row = D->GetIntegerField(TEXT("row"));
			const FVector Origin = Numbers(D, TEXT("origin"));
			const TSharedPtr<FJsonObject>* Group = Row > 0 ? Moving.Find(Row) : nullptr;
			if (Group)
			{
				AAlMover*& Mover = Rows.FindOrAdd(Row);
				if (!Mover)
				{
					FString Label;
					(*Group)->TryGetStringField(TEXT("name"), Label);
					const TArray<TSharedPtr<FJsonValue>>& M = (*Group)->GetArrayField(TEXT("matrix"));
					Mover = B.Spawn<AAlMover>(Pose(M), Label.IsEmpty() ? FString::Printf(TEXT("%s %d"), Section, Row) : Label, Name / TEXT("Moving"));
					Mover->Tags.Add(FName(Name / Part));
					// The converter names them; what they do follows from the name.
					if (Label.StartsWith(TEXT("Vestiaire")) || Label.StartsWith(TEXT("Acc")))
					{
						Mover->Kind = EAlMover::Door;
						Mover->Swing = Label.EndsWith(TEXT("droite")) ? -1 : 1;
					}
					else if (Label.StartsWith(TEXT("Rideau"))) Mover->Kind = EAlMover::Curtain;
					else if (Label.StartsWith(TEXT("Ligne"))) Mover->Kind = EAlMover::Moored;
					else if (Name == TEXT("second") && (Label.IsEmpty() || Label.StartsWith(TEXT("Cadran"))))
					{
						// A clock left running since 19:35: the angle it was captured at tells which hand it is.
						Mover->Kind = EAlMover::Hand;
						const double Spin = FMath::Atan2(M[1]->AsNumber(), M[5]->AsNumber()); // about its own axis, whatever way the dial faces
						const double Turned = FMath::Fmod(-Spin / UE_TWO_PI + 2, 1.);
						const double Hour = 27300. / 43200, Minute = 2100. / 3600;
						Mover->Period = FMath::Abs(Turned - Hour) < .01 ? 43200 : FMath::Abs(Turned - Minute) < .01 ? 3600 : FMath::Abs(Turned) < .01 || Turned > .99 ? 60 : 0;
					}
					else Mover->Kind = Name == TEXT("second") ? EAlMover::Toy : EAlMover::Moored;
					++Movers;
				}
				(bClear ? Mover->Glass : Mover->Body)->SetStaticMesh(Mesh);
				continue;
			}
			AStaticMeshActor* A = B.Spawn<AStaticMeshActor>(FTransform(Place(Origin.X, Origin.Y, Origin.Z)), MeshName, Name / Part);
			UStaticMeshComponent* C = A->GetStaticMeshComponent();
			C->SetStaticMesh(Mesh);
			C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
			C->SetGenerateOverlapEvents(false);
			C->SetCanEverAffectNavigation(false);
			if (bClear || D->GetBoolField(TEXT("glow")) || Part == TEXT("lantern")) C->SetCastShadow(false); // the light function is the glass's shadow
			else if (!Far.Contains(Part))
			{
				// AlRooms hides the halls nobody stands in; their walls must go on keeping the sun out of the others.
				C->bCastHiddenShadow = true;
				C->bAffectIndirectLightingWhileHidden = true;
			}
			if (MeshName.Contains(TEXT("_cell_R_")))
			{
				// The cover on its drum: its shape comes from its material, which the ray-traced and distance-field scenes do not see.
				C->SetBoundsScale(6);
				C->SetVisibleInRayTracing(false);
				C->bAffectDistanceFieldLighting = false;
				C->bAffectDynamicIndirectLighting = false;
			}
			else if (MeshName.Contains(TEXT("_cell_E_")))
			{
				C->bRenderInMainPass = false;
				C->bRenderInDepthPass = false;
				C->bVisibleInReflectionCaptures = false;
				C->bVisibleInRealTimeSkyCaptures = false;
			}
			A->Tags.Add(FName(Name / Part));
			if (D->HasTypedField<EJson::Boolean>(TEXT("stream")) && D->GetBoolField(TEXT("stream"))) A->Tags.Add(FName(TEXT("stream:") + Part));
			if (MeshName.EndsWith(TEXT("_cell_R_32")))
			{
				// The web version's slats reach halfway along the basin. A second length behind them reaches the drum.
				const float Long = 1077.7f;
				AStaticMeshActor* More = B.Spawn<AStaticMeshActor>(FTransform(Place(Origin.X, Origin.Y, Origin.Z) - FVector(0, Long, 0)), MeshName + TEXT("_more"), Name / Part);
				UStaticMeshComponent* M = More->GetStaticMeshComponent();
				M->SetStaticMesh(Mesh);
				M->SetCollisionEnabled(ECollisionEnabled::NoCollision);
				M->SetBoundsScale(6);
				M->SetVisibleInRayTracing(false);
				M->bAffectDistanceFieldLighting = false;
				M->bAffectDynamicIndirectLighting = false;
				More->Tags = A->Tags;
			}
			++Pieces;
		}
		for (const TSharedPtr<FJsonValue>& V : Json->GetArrayField(TEXT("solids")))
		{
			const FString MeshName = V->AsObject()->GetStringField(TEXT("name"));
			UStaticMesh* Mesh = Load<UStaticMesh>(FString::Printf(TEXT("%s/Collision/%s/SM_%s"), Home, Section, *MeshName));
			if (!Mesh) continue;
			AStaticMeshActor* A = B.Spawn<AStaticMeshActor>(FTransform::Identity, MeshName, Name / TEXT("Collision"));
			UStaticMeshComponent* C = A->GetStaticMeshComponent();
			C->SetStaticMesh(Mesh);
			C->SetCollisionProfileName(TEXT("BlockAll"));
			C->SetVisibility(false);
			C->SetCastShadow(false);
			A->SetActorHiddenInGame(true);
		}

		// Things that glow, gathered into lamps where they stand close together.
		struct FGlow { FVector At = FVector::ZeroVector; FLinearColor Light = FLinearColor(0, 0, 0, 0); double Weight = 0, Size = 0; FString Part; };
		TArray<FGlow> Glows;
		const bool bOwnLamps = Name == TEXT("second") || Name == TEXT("theatre"); // their lamps are listed below
		if (!bOwnLamps)
			for (const TSharedPtr<FJsonValue>& V : Json->GetArrayField(TEXT("lights")))
			{
				const TSharedPtr<FJsonObject> D = V->AsObject();
				const FString Part = D->GetStringField(TEXT("part"));
				const int32 Kind = D->GetIntegerField(TEXT("kind"));
				// Lit windows across the town glow by themselves.
				FString Map;
				D->TryGetStringField(TEXT("map"), Map);
				if (Map.Contains(TEXT("faubourg")) || Part == TEXT("horizon") || Kind == 3 || Kind == 0 || (Part == TEXT("hall5") && D->GetNumberField(TEXT("power")) < 1)) continue;
				const FVector Rgb = Numbers(D, TEXT("rgb")), At = Numbers(D, TEXT("at")), Size = Numbers(D, TEXT("size"));
				const double Light = D->GetNumberField(TEXT("power")) * D->GetNumberField(TEXT("area")) * (Part == TEXT("tubes") ? .2 : Kind == 34 ? .05 : Name == TEXT("nocturne") ? .8 : Part == TEXT("tower") ? 1.35 : .45); // tubes are round and half hidden, screens look one way
				if (Light * Rgb.GetMax() < .004) continue;
				FGlow* Near = Glows.FindByPredicate([&](const FGlow& G) { return G.Part == Part && FVector::Dist(G.At / G.Weight, At) < (Part == TEXT("tubes") ? 1.1 : .55); });
				if (!Near) { Near = &Glows.AddDefaulted_GetRef(); Near->Part = Part; }
				Near->At += At * Light;
				Near->Weight += Light;
				Near->Light += FLinearColor(FVector(Rgb * Light));
				Near->Size = FMath::Max(Near->Size, Size.GetMax());
			}
		for (const FGlow& G : Glows)
		{
			const FVector At = G.At / G.Weight;
			ULocalLightComponent* L = B.Lamp(Place(At.X, At.Y, At.Z), G.Light, FMath::Clamp(G.Size * 25, 1., 30.), 0, FVector::ForwardVector, 0, Name / G.Part, FString::Printf(TEXT("Lamp %s"), *G.Part));
			if (!L) continue;
			++Lamps;
			if (G.Part == TEXT("tubes") || (G.Part == TEXT("hall5") && At.X > 17.2 && At.X < 19.4 && At.Y > 1.7)) L->GetOwner()->Tags.Add(TEXT("neon")); // the sign's own light
		}
		if (Name == TEXT("second")) Floats = Rows;
		UE_LOG(LogAlImport, Display, TEXT("%s placed"), Section);
	}

	// The second hall's lamps, as its shader lists them.
	{
		const FVector Globes[] = { { 8.445, 3.055, -47 }, { 8.445, 3.055, -42 }, { 32.555, 3.055, -47 }, { 32.555, 3.055, -42 }, { 17.31, 3.055, -32.445 }, { 23.69, 3.055, -32.445 }, { 14.4, 3.55, -62 }, { 20.5, 3.55, -62 },
			{ 12.73, 2.38, -65.364 }, { 16.07, 2.38, -65.364 }, { 17.45, 2.38, -63.67 }, { 17.45, 2.38, -60.33 }, { 18.83, 2.38, -58.63 }, { 22.17, 2.38, -58.63 } };
		for (int32 I = 0; I < UE_ARRAY_COUNT(Globes); ++I)
			Lamps += B.Lamp(Place(Globes[I].X, Globes[I].Y, Globes[I].Z), FLinearColor(1, .559f, .21f) * ((I == 6 || I == 7 ? 1.32f : .6f) * UE_PI * 1.6f), 12, 0, FVector::ForwardVector, 0, I < 6 ? TEXT("second/court") : TEXT("second/link"), TEXT("Globe")) != nullptr;
		auto Tube = [&](FVector At, FVector Along, FLinearColor Flux) { Lamps += B.Lamp(Place(At.X, At.Y - .14, At.Z) /* under its housing */, Flux * float(UE_PI * Along.Size() * 1.6), 10, 0, FVector::DownVector, 80, At.Z > -42 ? TEXT("second/passage") : At.Z > -49 ? TEXT("second/changing") : At.Z > -60 ? TEXT("second/showers") : TEXT("second/gallery"), TEXT("Tube")) != nullptr; };
		const double Ys[] = { 2.51, 1.99, 2.11, 2.46 }, Zs[] = { -33.16, -35.86, -38.45, -40.85 }, Power[] = { .45, .66, 1.77, 2.88 };
		for (int32 I = 0; I < 4; ++I) Tube(FVector(-2.885, Ys[I], Zs[I]), FVector(.543, 0, 0), FMath::Lerp(FLinearColor(1, .648f, .291f), FLinearColor(.69f, .94f, 1), I / 3.f) * float(Power[I]));
		const FLinearColor White(2.25f, 3.0f, 3.65f);
		for (const double X : { -7.1, -2.5, 2.56 })
		{
			Tube(FVector(X, 3.31, -43.97), FVector(.75, 0, 0), White);
			Tube(FVector(X, 3.31, -47.48), FVector(.75, 0, 0), White);
			if (X == -2.5) Tube(FVector(X, 3.11, -56.37), FVector(.75, 0, 0), White);
			else Tube(FVector(X, 3.31, -52.05), FVector(.75, 0, 0), White);
		}
		for (int32 I = 0; I < 6; ++I) Tube(FVector(8.94, -.418, -70.5 - 3 * I), FVector(0, 0, 1.04), FLinearColor(1.16f, .65f, .27f));
	}
	// The cinema's, from its uniforms: position and size, colour, the axis of the shade and what kind it is.
	{
		const TSharedPtr<FJsonObject> Uniforms = LoadJson(Source / TEXT("capture/export/uniforms.json"));
		const TArray<TSharedPtr<FJsonValue>>& F = Uniforms->GetObjectField(TEXT("theatre"))->GetArrayField(TEXT("fixture"));
		for (int32 I = 0; I + 11 < F.Num(); I += 12)
		{
			auto At = [&](int32 K) { return F[I + K]->AsNumber(); };
			const int32 Kind = int32(At(11));
			const FVector Axis = Turn(FVector(At(8), At(9), At(10))).GetSafeNormal();
			// Globes and wall brackets throw light all round; hoods and the projector throw it one way.
			const double Cone = Kind == 7 ? 9 : Kind == 1 ? 60 : Kind == 6 ? 74 : 0;
			ULocalLightComponent* L = B.Lamp(Place(At(0), At(1), At(2)) + Axis * 6, FLinearColor(At(4), At(5), At(6)) * 2.f, At(3) * 25, 0, Axis, Cone, TEXT("theatre"), FString::Printf(TEXT("Fixture %d"), Kind));
			if (!L) continue;
			++Lamps;
			if (Kind == 7) L->GetOwner()->Tags[1] = TEXT("projector"); // it has its own switch
		}
	}

	// A stage lamp left on its trunk in the foyer; it still works.
	if (ULocalLightComponent* L = B.Lamp(Place(4.16, -1.75, -111.32), FLinearColor(110, 78, 42), 8, 0, Turn(FVector(-.55, .07, -.83)).GetSafeNormal(), 28, TEXT("theatre"), TEXT("Stage lamp")))
	{
		L->GetOwner()->Tags[1] = TEXT("stage");
		++Lamps;
	}

	// Daylight that comes to the cinema through its tank: down from the surface, and out through the great window.
	auto Sheet = [&](const FVector& At, const FVector& Axis, double Wide, double High, FLinearColor Candela, const TCHAR* Label, const TCHAR* Area = TEXT("theatre"))
	{
		ARectLight* A = B.Spawn<ARectLight>(FTransform(Axis.Rotation(), At), Label, FString(Area) / TEXT("Lights"));
		URectLightComponent* L = A->RectLightComponent;
		L->SetMobility(EComponentMobility::Movable);
		L->SetIntensityUnits(ELightUnits::Candelas);
		L->SetIntensity(Candela.GetMax());
		L->SetLightColor(Candela / Candela.GetMax());
		L->SetSourceWidth(Wide);
		L->SetSourceHeight(High);
		L->SetBarnDoorLength(0);
		L->SetAttenuationRadius(2600);
		A->Tags.Add(FName(FString(Area) / TEXT("lamps")));
		++Lamps;
	};
	Sheet(Place(0, -.3, -144.1), FVector::DownVector, 1900, 1550, FLinearColor(48, 92, 90), TEXT("Tank surface"));
	Sheet(Place(0, -2.4, -133.9), FVector::YAxisVector, 1560, 430, FLinearColor(1.5f, 9.f, 10.f), TEXT("Tank window"));
	// The filter room has one high window, and little else.
	Sheet(Place(-.5, 3.1, -31.3), FVector(0, 1, -.35).GetSafeNormal(), 190, 75, FLinearColor(2.6f, 2.5f, 2.3f), TEXT("Filter room window"), TEXT("hall"));

	// What a hand can work, each where the web build drew the thing itself.
	struct FUse { EAlUse Kind; double X, Y, Z; const TCHAR* Circuit; bool bOn; double Size; const TCHAR* Tag; };
	const FUse Uses[] = {
		{ EAlUse::LightSwitch, -.92, 1.2, -49.17, TEXT("second/changing"), true, 24, nullptr },
		{ EAlUse::Shower, -4.24, 1.15, -52.12, TEXT("stream:showers"), true, 34, nullptr },
		{ EAlUse::LightSwitch, 3.11, -1.02, -107.36, nullptr, true, 26, nullptr },
		{ EAlUse::LightSwitch, 4.36, -1.72, -111., TEXT("stage"), false, 34, nullptr },
		{ EAlUse::Projector, -1.27, -.97, -118.3, nullptr, true, 30, nullptr },
		{ EAlUse::Bell, 5.66, -1.95, -115.74, nullptr, true, 24, nullptr },
		{ EAlUse::LightSwitch, .396, -4.2, -154.93, TEXT("theatre"), true, 22, nullptr },
		{ EAlUse::Cover, -8.6, .7, -154.1, nullptr, false, 45, nullptr },
		{ EAlUse::Phone, 43.13, 5.11, -200.3, nullptr, false, 17, nullptr },
		{ EAlUse::Radio, 41.51, 5.4, -202.13, nullptr, false, 28, nullptr },
		{ EAlUse::LightSwitch, 42.95, 5.4, -199.07, TEXT("marees/tower"), true, 20, nullptr },
		{ EAlUse::Arcade, 15., .96, -271.45, nullptr, false, 45, TEXT("pinball") },
		{ EAlUse::Arcade, 15.92, 1.5, -271.85, nullptr, false, 38, nullptr },
		{ EAlUse::Neon, 18.3, 1.5, -253.05, TEXT("neon"), true, 34, nullptr },
		// Something to do in every place: found by probing the views from each starting point.
		{ EAlUse::Seat, -2.56, .5, 17.3, nullptr, true, 40, nullptr },                         // the old hall: a chair left by the window
		{ EAlUse::Pump, -.99, 1.4, -27., nullptr, false, 32, nullptr },                       // the filter's valve wheel
		{ EAlUse::Whistle, 11.8, 1.2, -139.2, nullptr, true, 35, nullptr },                   // the lifeguard's chair by the diving pool
		{ EAlUse::Gramophone, 30.5, 1.2, -138.25, nullptr, false, 30, nullptr },              // on the winter garden's bar
		{ EAlUse::Seat, 20.48, .45, -151.35, nullptr, true, 40, nullptr },                    // a café chair under the tree
		{ EAlUse::Waves, 17.6, 1.5, -171.6, nullptr, true, 30, nullptr },                     // by the warning sign at the wave pool
		{ EAlUse::Seat, 8.9, .45, -184.63, nullptr, true, 45, nullptr },                      // the bench before the cabins
		{ EAlUse::Seat, 9.1, .3, -181.57, nullptr, true, 45, nullptr },                       // deckchairs
		{ EAlUse::Seat, 10.43, .5, -207.86, nullptr, true, 45, nullptr },
		{ EAlUse::Seat, 9.24, .45, -187.79, nullptr, true, 45, nullptr },
		{ EAlUse::Knock, 8.4, 1.35, -182.34, nullptr, true, 25, nullptr },                    // cabin doors 4, 7, 19 and 21
		{ EAlUse::Knock, 8.6, 1.45, -186.76, nullptr, true, 25, nullptr },
		{ EAlUse::Knock, 8.4, 1.45, -205.36, nullptr, true, 25, nullptr },
		{ EAlUse::Knock, 8.4, 1.45, -208.51, nullptr, true, 25, nullptr } };
	for (const FUse& U : Uses)
	{
		AAlUse* A = B.Spawn<AAlUse>(FTransform(Place(U.X, U.Y, U.Z)), StaticEnum<EAlUse>()->GetNameStringByValue(int64(U.Kind)), TEXT("World/Usable"));
		A->Kind = U.Kind;
		A->Circuit = U.Circuit ? FName(U.Circuit) : NAME_None;
		A->bOn = U.bOn;
		A->Touch->SetBoxExtent(FVector(U.Size));
		if (U.Tag) A->Tags.Add(U.Tag);
	}

	// Floats drifted from the second hall into the Iris basin, the diving pool and La Nocturne.
	struct FSpare { int32 Row; double X, Z; const TCHAR* Tag; };
	const FSpare Spares[] = { { 22, 19, -47, TEXT("second/basin") }, { 25, 22.5, -42, TEXT("second/basin") }, { 41, 3, -141, TEXT("theatre/plunge") }, { 50, -1, -147, TEXT("theatre/plunge") },
		{ 22, 31, -267, TEXT("nocturne/basin5") }, { 41, 28, -259, TEXT("nocturne/basin5") }, { 25, 33, -254, TEXT("nocturne/basin5") } };
	for (const FSpare& S : Spares)
	{
		const AAlMover* From = Floats.FindRef(S.Row);
		if (!From) continue;
		AAlMover* A = B.Spawn<AAlMover>(FTransform(From->GetActorQuat(), Place(S.X, .25, S.Z)), FString::Printf(TEXT("%s float"), S.Tag), TEXT("World/Floats"));
		A->Kind = EAlMover::Toy;
		A->Body->SetStaticMesh(From->Body->GetStaticMesh());
		A->Glass->SetStaticMesh(From->Glass->GetStaticMesh());
		A->Tags.Add(S.Tag);
		++Movers;
	}

	// Where each chapter starts.
	const TSharedPtr<FJsonObject> Poses = LoadJson(Source / TEXT("capture/reference/poses.json"));
	for (const auto& Start : Poses->Values)
	{
		const TSharedPtr<FJsonObject> P = Start.Value->AsObject();
		const FVector Eye = Numbers(P, TEXT("pos")), Look = Numbers(P, TEXT("rot"));
		// Web yaw turns from -z towards -x.
		const FRotator Facing(FMath::RadiansToDegrees(Look.X), FMath::RadiansToDegrees(FMath::Atan2(-FMath::Cos(Look.Y), -FMath::Sin(Look.Y))), 0);
		APlayerStart* A = B.Spawn<APlayerStart>(FTransform(Facing, Place(Eye.X, Eye.Y, Eye.Z)), FString(Start.Key), TEXT("World/Starts"));
		A->PlayerStartTag = FName(*FString(Start.Key));
	}

	const bool bSaved = Save(W);
	UE_LOG(LogAlImport, Display, TEXT("Level: %d pieces, %d moving, %d lamps, %d limits, %d missing, %s"), Pieces, Movers, Lamps, Limits->Boxes.Num(), Missing, bSaved ? TEXT("saved") : TEXT("NOT SAVED"));
}
