#include "AlImportCommandlet.h"
#include "AlImportShared.h"

#include "Curves/CurveFloat.h"
#include "Engine/StaticMesh.h"
#include "Engine/Texture2D.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionCollectionParameter.h"
#include "Materials/MaterialExpressionCameraPositionWS.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionEyeAdaptation.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionSceneTexture.h"
#include "Materials/MaterialExpressionSingleLayerWaterMaterialOutput.h"
#include "Materials/MaterialExpressionTextureObjectParameter.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialExpressionWorldPosition.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Materials/MaterialParameterCollection.h"
#include "MeshDescription.h"
#include "PhysicsEngine/BodySetup.h"
#include "StaticMeshAttributes.h"

using namespace AlImport;

namespace
{
/** A material made of one or two Custom nodes whose code lives in Shaders/Main. */
struct FMaker
{
	UMaterial* M;
	UMaterialParameterCollection* World;
	TMap<FName, UMaterialExpression*> Shared;

	FMaker(const FString& Name, UMaterialParameterCollection* InWorld) : M(Make<UMaterial>(FString::Printf(TEXT("%s/Materials/%s"), Home, *Name))), World(InWorld)
	{
		M->PreEditChange(nullptr);
		M->GetExpressionCollection().Empty();
	}
	template <class T> T* Add()
	{
		T* E = NewObject<T>(M);
		E->Material = M;
		M->GetExpressionCollection().AddExpression(E);
		return E;
	}
	UMaterialExpressionCustom* Node(const TCHAR* Body, const TCHAR* Include, ECustomMaterialOutputType Type)
	{
		auto* N = Add<UMaterialExpressionCustom>();
		N->Description = Body;
		N->Code = FString::Printf(TEXT("// The included body ends with its own return.\n#include \"/Afterlight/Main/%s.ush\"\n"), Body);
		if (Include) N->IncludeFilePaths = { FString::Printf(TEXT("/Afterlight/%s.ush"), Include) };
		N->OutputType = Type;
		N->Inputs.Reset();
		return N;
	}
	void In(UMaterialExpressionCustom* N, const TCHAR* Name, UMaterialExpression* E, int32 Out = 0)
	{
		FCustomInput& I = N->Inputs.AddDefaulted_GetRef();
		I.InputName = Name;
		I.Input.Connect(Out, E);
	}
	UMaterialExpression* Scalar(const TCHAR* Name, float V)
	{
		if (UMaterialExpression** Found = Shared.Find(Name)) return *Found;
		auto* E = Add<UMaterialExpressionScalarParameter>();
		E->ParameterName = Name;
		E->DefaultValue = V;
		return Shared.Add(Name, E);
	}
	UMaterialExpression* Vector(const TCHAR* Name, const FLinearColor& V)
	{
		if (UMaterialExpression** Found = Shared.Find(Name)) return *Found;
		auto* E = Add<UMaterialExpressionVectorParameter>();
		E->ParameterName = Name;
		E->DefaultValue = V;
		return Shared.Add(Name, E);
	}
	UMaterialExpression* Global(const TCHAR* Name)
	{
		auto* E = Add<UMaterialExpressionCollectionParameter>();
		E->Collection = World;
		E->ParameterName = Name;
		E->ParameterId = World->GetParameterId(Name);
		return E;
	}
	UMaterialExpression* Scene(ESceneTextureId Id)
	{
		auto* E = Add<UMaterialExpressionSceneTexture>();
		E->SceneTextureId = Id;
		return E;
	}
	UMaterial* Done()
	{
		M->PostEditChange();
		Compile(M);
		Save(M);
		return M;
	}
};

void Out(UMaterialExpressionCustom* N, const TCHAR* Name, ECustomMaterialOutputType Type)
{
	FCustomOutput& O = N->AdditionalOutputs.AddDefaulted_GetRef();
	O.OutputName = Name;
	O.OutputType = Type;
}

/** A metre square, facing up, cut into cells so that a wave can bend it. */
void Grid(const FString& Name, int32 Nx, int32 Ny)
{
	UStaticMesh* Mesh = Make<UStaticMesh>(FString::Printf(TEXT("%s/World/%s"), Home, *Name));
	Mesh->PreEditChange(nullptr);
	FMeshDescription D;
	FStaticMeshAttributes A(D);
	A.Register();
	const FPolygonGroupID Group = D.CreatePolygonGroup();
	A.GetPolygonGroupMaterialSlotNames()[Group] = TEXT("Water");
	TArray<FVertexInstanceID> I;
	for (int32 Y = 0; Y <= Ny; ++Y)
		for (int32 X = 0; X <= Nx; ++X)
		{
			const FVertexID V = D.CreateVertex();
			A.GetVertexPositions()[V] = FVector3f(100.f * X / Nx - 50, 100.f * Y / Ny - 50, 0);
			const FVertexInstanceID In = D.CreateVertexInstance(V);
			A.GetVertexInstanceNormals()[In] = FVector3f::UpVector;
			A.GetVertexInstanceTangents()[In] = FVector3f::ForwardVector;
			A.GetVertexInstanceBinormalSigns()[In] = 1;
			A.GetVertexInstanceUVs().Set(In, 0, FVector2f(float(X) / Nx, float(Y) / Ny));
			I.Add(In);
		}
	for (int32 Y = 0; Y < Ny; ++Y)
		for (int32 X = 0; X < Nx; ++X)
		{
			const int32 K = Y * (Nx + 1) + X;
			const FVertexInstanceID T0[3] = { I[K], I[K + Nx + 1], I[K + 1] }, T1[3] = { I[K + 1], I[K + Nx + 1], I[K + Nx + 2] };
			D.CreateTriangle(Group, T0);
			D.CreateTriangle(Group, T1);
		}
	Mesh->GetStaticMaterials().Reset();
	Mesh->GetStaticMaterials().Add(FStaticMaterial(Load<UMaterial>(FString(Home) + TEXT("/Materials/M_Water")), TEXT("Water"), TEXT("Water")));
	Mesh->SetNumSourceModels(1);
	FMeshBuildSettings& B = Mesh->GetSourceModel(0).BuildSettings;
	B.bRecomputeNormals = B.bRecomputeTangents = B.bGenerateLightmapUVs = false;
	*Mesh->CreateMeshDescription(0) = MoveTemp(D);
	Mesh->CommitMeshDescription(0);
	Mesh->bGenerateMeshDistanceField = false;
	// The breaker lifts and leans the surface beyond its flat bounds.
	Mesh->SetPositiveBoundsExtension(FVector(0, 0, 200));
	Mesh->SetNegativeBoundsExtension(FVector(0, 0, 50));
	Mesh->Build(true);
	Mesh->CreateBodySetup();
	Save(Mesh);
}

/** Nine thousand streaks: the corners of each in the first coordinates, where it falls in the others. */
/** Small quads with a seed each, for a material to throw about. */
void Drops(const TCHAR* Name, int32 Count, FVector3f Box)
{
	UStaticMesh* Mesh = Make<UStaticMesh>(FString(Home) + TEXT("/World/SM_") + Name);
	Mesh->PreEditChange(nullptr);
	FMeshDescription D;
	FStaticMeshAttributes A(D);
	A.Register();
	A.GetVertexInstanceUVs().SetNumChannels(3);
	const FPolygonGroupID Group = D.CreatePolygonGroup();
	A.GetPolygonGroupMaterialSlotNames()[Group] = TEXT("Rain");
	FRandomStream Random(1935);
	for (int32 I = 0; I < Count; ++I)
	{
		const FVector3f Seed(Random.FRand(), Random.FRand(), Random.FRand());
		FVertexInstanceID In[4];
		for (int32 K = 0; K < 4; ++K)
		{
			const FVector2f Corner(K & 1, K >> 1);
			const FVertexID V = D.CreateVertex();
			A.GetVertexPositions()[V] = FVector3f((Seed.X - .5f) * Box.X + Corner.X * 2, (Seed.Y - .5f) * Box.Y, (Seed.Z - .5f) * Box.Z + Corner.Y * 30);
			In[K] = D.CreateVertexInstance(V);
			A.GetVertexInstanceNormals()[In[K]] = FVector3f(0, -1, 0);
			A.GetVertexInstanceTangents()[In[K]] = FVector3f::ForwardVector;
			A.GetVertexInstanceBinormalSigns()[In[K]] = 1;
			A.GetVertexInstanceUVs().Set(In[K], 0, Corner);
			A.GetVertexInstanceUVs().Set(In[K], 1, FVector2f(Seed.X, Seed.Y));
			A.GetVertexInstanceUVs().Set(In[K], 2, FVector2f(Seed.Z, 0));
		}
		const FVertexInstanceID T0[3] = { In[0], In[1], In[2] }, T1[3] = { In[1], In[3], In[2] };
		D.CreateTriangle(Group, T0);
		D.CreateTriangle(Group, T1);
	}
	Mesh->GetStaticMaterials().Reset();
	Mesh->GetStaticMaterials().Add(FStaticMaterial(Load<UMaterial>(FString(Home) + TEXT("/Materials/M_") + Name), TEXT("Rain"), TEXT("Rain")));
	Mesh->SetNumSourceModels(1);
	FMeshBuildSettings& B = Mesh->GetSourceModel(0).BuildSettings;
	B.bRecomputeNormals = B.bRecomputeTangents = B.bGenerateLightmapUVs = false;
	B.bUseFullPrecisionUVs = true;
	*Mesh->CreateMeshDescription(0) = MoveTemp(D);
	Mesh->CommitMeshDescription(0);
	Mesh->bGenerateMeshDistanceField = false;
	Mesh->SetPositiveBoundsExtension(FVector(Box) / 2);
	Mesh->SetNegativeBoundsExtension(FVector(Box) / 2);
	Mesh->Build(true);
	Mesh->CreateBodySetup();
	Save(Mesh);
}
}

void UAlImportCommandlet::BuildWorldAssets()
{
	World = Load<UMaterialParameterCollection>(FString(Home) + TEXT("/World/MPC_World"));
	check(World);
	UTexture* Noise = Picture(TEXT("/noise.webp"));
	{
		FMaker K(TEXT("M_Water"), World);
		K.M->SetShadingModel(MSM_SingleLayerWater);
		K.M->BlendMode = BLEND_Opaque;
		K.M->TwoSided = true;
		K.M->bTangentSpaceNormal = false;
		auto* Where = K.Add<UMaterialExpressionWorldPosition>();
		Where->WorldPositionShaderOffset = WPT_ExcludeAllShaderOffsets;
		auto* N = K.Node(TEXT("Water"), TEXT("AfterlightWater"), CMOT_Float3);
		auto* L = K.Node(TEXT("WaterLift"), TEXT("AfterlightWater"), CMOT_Float3);
		auto* Map = K.Add<UMaterialExpressionTextureObjectParameter>();
		Map->ParameterName = TEXT("Noise");
		Map->Texture = Noise;
		Map->SamplerType = SAMPLERTYPE_LinearColor;
		K.In(N, TEXT("Noise"), Map);
		K.In(L, TEXT("At"), Where);
		// NVIDIA WaveWorks' local waves (UAlWaves): displacements move the surface, gradients and foam shade it.
		for (const TCHAR* Name : { TEXT("Ripples"), TEXT("Slopes") })
		{
			auto* Sim = K.Add<UMaterialExpressionTextureObjectParameter>();
			Sim->ParameterName = Name;
			Sim->Texture = Noise; // a stand-in until the simulation runs on this water
			Sim->SamplerType = SAMPLERTYPE_LinearColor;
			K.In(FCString::Strcmp(Name, TEXT("Ripples")) == 0 ? L : N, Name, Sim);
		}
		for (auto* To : { N, L })
		{
			K.In(To, TEXT("Chop"), K.Scalar(TEXT("Chop"), 1));
			K.In(To, TEXT("Breaker"), K.Vector(TEXT("Breaker"), FLinearColor(-36, 1, 0, 0)), 5);
			K.In(To, TEXT("Origin"), K.Vector(TEXT("Origin"), FLinearColor(0, 0, 0)));
			K.In(To, TEXT("Domain"), K.Vector(TEXT("Domain"), FLinearColor(0, 0, 1, 0)), 5);
		}
		K.In(N, TEXT("Outdoor"), K.Scalar(TEXT("Outdoor"), 0));
		K.In(N, TEXT("Scum"), K.Scalar(TEXT("Scum"), 0));
		K.In(N, TEXT("Through"), K.Scalar(TEXT("Through"), 1));
		K.In(N, TEXT("Rain"), K.Global(TEXT("Rain")));
		for (int32 R = 1; R <= 8; ++R) K.In(N, *FString::Printf(TEXT("Ring%d"), R), K.Vector(*FString::Printf(TEXT("Ring_%d"), R - 1), FLinearColor(0, 0, -100, 0)), 5);
		Out(N, TEXT("Normal"), CMOT_Float3);
		Out(N, TEXT("Rough"), CMOT_Float1);
		Out(N, TEXT("Foam"), CMOT_Float1);
		Out(N, TEXT("Glow"), CMOT_Float3);
		N->RebuildOutputs();
		UMaterialEditorOnlyData* Results = K.M->GetEditorOnlyData();
		Results->BaseColor.Connect(0, N);
		Results->Normal.Connect(1, N);
		Results->Roughness.Connect(2, N);
		Results->Opacity.Connect(3, N); // foam hides the water under it
		Results->EmissiveColor.Connect(4, N);
		Results->WorldPositionOffset.Connect(0, L);
		auto* Water = K.Add<UMaterialExpressionSingleLayerWaterMaterialOutput>();
		// Per centimetre.
		Water->ScatteringCoefficients.Connect(0, K.Vector(TEXT("Scatter"), FLinearColor(.0001f, .0004f, .0006f)));
		Water->AbsorptionCoefficients.Connect(0, K.Vector(TEXT("Absorb"), FLinearColor(.00227f, .00063f, .0003f)));
		Water->PhaseG.Connect(0, K.Scalar(TEXT("Phase"), .3f));
		K.Done();
	}
	auto Water = [&](const TCHAR* Name, FLinearColor Absorb, FLinearColor Scatter, float Chop, float Outdoor, float Scum, FLinearColor Origin)
	{
		auto* MI = Make<UMaterialInstanceConstant>(FString::Printf(TEXT("%s/Materials/Water/MI_%s"), Home, Name));
		MI->PreEditChange(nullptr);
		MI->ClearParameterValuesEditorOnly();
		MI->SetParentEditorOnly(Load<UMaterial>(FString(Home) + TEXT("/Materials/M_Water")));
		// Given per metre.
		MI->SetVectorParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Absorb")), Absorb * .01f);
		MI->SetVectorParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Scatter")), Scatter * .01f);
		MI->SetVectorParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Origin")), Origin);
		MI->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Chop")), Chop);
		MI->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Outdoor")), Outdoor);
		MI->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Scum")), Scum);
		MI->PostEditChange();
		Save(MI);
	};
	Water(TEXT("Pool"), FLinearColor(.227f, .063f, .030f), FLinearColor(.004f, .03f, .05f), .55f, 0, 0, FLinearColor::Black);
	Water(TEXT("Iris"), FLinearColor(.354f, .234f, .259f), FLinearColor(.004f, .02f, .02f), .3f, 0, 0, FLinearColor::Black);
	Water(TEXT("Tank"), FLinearColor(.21f, .085f, .078f), FLinearColor(.004f, .028f, .026f), .55f, 0, .12f, FLinearColor::Black);
	Water(TEXT("Waves"), FLinearColor(.632f, .276f, .317f), FLinearColor(.02f, .07f, .075f), 2.2f, 1, 0, FLinearColor(29, -178, 0));
	Water(TEXT("Night"), FLinearColor(.243f, .176f, .192f), FLinearColor(.01f, .02f, .025f), .4f, 0, .1f, FLinearColor::Black);
	Water(TEXT("Black"), FLinearColor(6, 5, 5.5f), FLinearColor(.1f, .14f, .1f), .12f, 0, 1, FLinearColor::Black);
	{
		FMaker K(TEXT("M_Depths"), World);
		K.M->MaterialDomain = MD_PostProcess;
		K.M->BlendableLocation = BL_SceneColorBeforeDOF;
		auto* N = K.Node(TEXT("Depths"), nullptr, CMOT_Float3);
		K.In(N, TEXT("Picture"), K.Scene(PPI_PostProcessInput0));
		K.In(N, TEXT("Far"), K.Scene(PPI_SceneDepth));
		K.In(N, TEXT("Power"), K.Global(TEXT("PowerTheatre")));
		K.M->GetEditorOnlyData()->EmissiveColor.Connect(0, N);
		K.Done();
	}
	{
		FMaker K(TEXT("M_Lens"), World);
		K.M->MaterialDomain = MD_PostProcess;
		K.M->BlendableLocation = BL_ReplacingTonemapper;
		auto* N = K.Node(TEXT("Lens"), nullptr, CMOT_Float3);
		K.In(N, TEXT("Picture"), K.Scene(PPI_PostProcessInput0));
		K.In(N, TEXT("Bloom"), K.Scene(PPI_PostProcessInput2));
		K.In(N, TEXT("Far"), K.Scene(PPI_SceneDepth));
		K.In(N, TEXT("Gain"), K.Add<UMaterialExpressionEyeAdaptation>());
		K.In(N, TEXT("ToSun"), K.Vector(TEXT("ToSun"), FLinearColor(-.8686f, -.4029f, .2885f)));
		const TTuple<const TCHAR*, float> Values[] = { { TEXT("Body"), 1.f }, { TEXT("Distort"), .103f }, { TEXT("Fringe"), .00062f }, { TEXT("Sharp"), .95f }, { TEXT("Halo"), 1.f }, { TEXT("Grain"), .019f }, { TEXT("Maritime"), 0.f }, { TEXT("Sunny"), 1.f }, { TEXT("Open"), 1.f }, { TEXT("Least"), 0.f }, { TEXT("Widest"), 7.8f } };
		for (const auto& V : Values) K.In(N, V.Get<0>(), K.Scalar(V.Get<0>(), V.Get<1>()));
		K.M->GetEditorOnlyData()->EmissiveColor.Connect(0, N);
		K.Done();
	}
	{
		// How far the web camera opens for a picture of a given mean luminance, less what the engine would do by itself.
		UCurveFloat* Iris = Make<UCurveFloat>(FString(Home) + TEXT("/World/C_Iris"));
		Iris->FloatCurve.Reset();
		for (float Ev = -10; Ev <= 8.01f; Ev += .5f)
		{
			const float L = FMath::Pow(2.f, Ev);
			const float Power = .62f + .29f * (1 - FMath::SmoothStep(.017f, .068f, L));
			const float Gain = FMath::Clamp(FMath::Pow(.104f / L, Power), .385f, 7.8f);
			// Unreal looks it up by EV100: log2(luminance / .18).
			Iris->FloatCurve.AddKey(Ev + 2.474f, FMath::Log2(Gain * L / .18f));
		}
		Save(Iris);
	}
	{
		FMaker K(TEXT("M_Sky"), World);
		K.M->SetShadingModel(MSM_Unlit);
		K.M->TwoSided = true;
		K.M->bIsSky = true;
		auto* N = K.Node(TEXT("Sky"), nullptr, CMOT_Float3);
		auto Map = [&](const TCHAR* Name, const TCHAR* Path, bool bData)
		{
			auto* T = K.Add<UMaterialExpressionTextureObjectParameter>();
			T->ParameterName = Name;
			T->Texture = Picture(Path);
			T->SamplerType = bData ? SAMPLERTYPE_LinearColor : SAMPLERTYPE_Color;
			K.In(N, Name, T);
		};
		Map(TEXT("Stratus"), TEXT("/theatre/stratus.webp"), true);
		Map(TEXT("Vault"), TEXT("/marees/cloud-vault.webp"), false);
		Map(TEXT("Scud"), TEXT("/marees/low-scud.webp"), false);
		Map(TEXT("Noise"), TEXT("/noise.webp"), true);
		const TTuple<const TCHAR*, float> Values[] = { { TEXT("Storm"), 0.f }, { TEXT("Night"), 0.f }, { TEXT("Flash"), 0.f }, { TEXT("Disc"), 1.f } };
		for (const auto& V : Values) K.In(N, V.Get<0>(), K.Scalar(V.Get<0>(), V.Get<1>()));
		K.M->GetEditorOnlyData()->EmissiveColor.Connect(0, N);
		K.Done();
	}
	{
		FMaker K(TEXT("M_Rain"), World);
		K.M->SetShadingModel(MSM_Unlit);
		K.M->BlendMode = BLEND_Translucent;
		K.M->TwoSided = true;
		K.M->bUseEmissiveForDynamicAreaLighting = false;
		auto Uv = [&](int32 Channel)
		{
			auto* T = K.Add<UMaterialExpressionTextureCoordinate>();
			T->CoordinateIndex = Channel;
			return T;
		};
		auto* Where = K.Add<UMaterialExpressionWorldPosition>();
		Where->WorldPositionShaderOffset = WPT_ExcludeAllShaderOffsets;
		auto* Roofs = K.Add<UMaterialExpressionTextureObjectParameter>();
		Roofs->ParameterName = TEXT("Roofs");
		Roofs->Texture = Noise;
		Roofs->SamplerType = SAMPLERTYPE_LinearColor;
		auto* L = K.Node(TEXT("RainFall"), nullptr, CMOT_Float3);
		K.In(L, TEXT("Corner"), Uv(0));
		K.In(L, TEXT("Seed"), Uv(1));
		K.In(L, TEXT("Extra"), Uv(2));
		K.In(L, TEXT("At"), Where);
		K.In(L, TEXT("Eye"), K.Add<UMaterialExpressionCameraPositionWS>());
		K.In(L, TEXT("Roofs"), Roofs);
		K.In(L, TEXT("Roof"), K.Vector(TEXT("Roof"), FLinearColor(0, 0, 8000, 3000)), 5);
		K.In(L, TEXT("Amount"), K.Scalar(TEXT("Amount"), 1));
		auto* N = K.Node(TEXT("RainLook"), nullptr, CMOT_Float3);
		K.In(N, TEXT("Corner"), Uv(0));
		K.In(N, TEXT("Flash"), K.Scalar(TEXT("Flash"), 0));
		Out(N, TEXT("Cover"), CMOT_Float1);
		N->RebuildOutputs();
		K.M->GetEditorOnlyData()->EmissiveColor.Connect(0, N);
		K.M->GetEditorOnlyData()->Opacity.Connect(1, N);
		K.M->GetEditorOnlyData()->WorldPositionOffset.Connect(0, L);
		K.Done();
	}
	Drops(TEXT("Rain"), 9000, FVector3f(1900, 1900, 1300));
	{
		FMaker K(TEXT("M_Spray"), World);
		K.M->SetShadingModel(MSM_DefaultLit);
		K.M->BlendMode = BLEND_Translucent;
		K.M->TranslucencyLightingMode = TLM_VolumetricNonDirectional;
		K.M->TwoSided = true;
		auto Uv = [&](int32 Channel)
		{
			auto* T = K.Add<UMaterialExpressionTextureCoordinate>();
			T->CoordinateIndex = Channel;
			return T;
		};
		auto* Where = K.Add<UMaterialExpressionWorldPosition>();
		Where->WorldPositionShaderOffset = WPT_ExcludeAllShaderOffsets;
		auto* L = K.Node(TEXT("SprayFly"), nullptr, CMOT_Float3);
		K.In(L, TEXT("Corner"), Uv(0));
		K.In(L, TEXT("Seed"), Uv(1));
		K.In(L, TEXT("Extra"), Uv(2));
		K.In(L, TEXT("At"), Where);
		K.In(L, TEXT("Eye"), K.Add<UMaterialExpressionCameraPositionWS>());
		K.In(L, TEXT("Origin"), K.Vector(TEXT("Origin"), FLinearColor(0, 0, 0)));
		K.In(L, TEXT("Start"), K.Scalar(TEXT("Start"), -100));
		K.In(L, TEXT("Strength"), K.Scalar(TEXT("Strength"), 1));
		auto* N = K.Node(TEXT("SprayLook"), nullptr, CMOT_Float3);
		K.In(N, TEXT("Corner"), Uv(0));
		Out(N, TEXT("Cover"), CMOT_Float1);
		Out(N, TEXT("Rough"), CMOT_Float1);
		N->RebuildOutputs();
		K.M->GetEditorOnlyData()->BaseColor.Connect(0, N);
		K.M->GetEditorOnlyData()->Opacity.Connect(1, N);
		K.M->GetEditorOnlyData()->Roughness.Connect(2, N);
		K.M->GetEditorOnlyData()->WorldPositionOffset.Connect(0, L);
		K.Done();
	}
	Drops(TEXT("Spray"), 1100, FVector3f(500, 500, 500));
	{
		FMaker K(TEXT("M_Print"), World);
		K.M->MaterialDomain = MD_DeferredDecal;
		K.M->BlendMode = BLEND_Translucent;
		auto* N = K.Node(TEXT("Print"), nullptr, CMOT_Float3);
		auto* Map = K.Add<UMaterialExpressionTextureObjectParameter>();
		Map->ParameterName = TEXT("Noise");
		Map->Texture = Noise;
		Map->SamplerType = SAMPLERTYPE_LinearColor;
		K.In(N, TEXT("Noise"), Map);
		K.In(N, TEXT("Uv"), K.Add<UMaterialExpressionTextureCoordinate>());
		K.In(N, TEXT("Foot"), K.Scalar(TEXT("Foot"), 1));
		K.In(N, TEXT("Wet"), K.Scalar(TEXT("Wet"), 1));
		Out(N, TEXT("Cover"), CMOT_Float1);
		Out(N, TEXT("Rough"), CMOT_Float1);
		N->RebuildOutputs();
		K.M->GetEditorOnlyData()->BaseColor.Connect(0, N);
		K.M->GetEditorOnlyData()->Opacity.Connect(1, N);
		K.M->GetEditorOnlyData()->Roughness.Connect(2, N);
		K.Done();
	}
	{
		FMaker K(TEXT("M_Pane"), World);
		K.M->MaterialDomain = MD_LightFunction;
		K.M->bForceCompatibleWithLightFunctionAtlas = true; // or its colours are lost
		auto* N = K.Node(TEXT("Pane"), nullptr, CMOT_Float3);
		auto* Map = K.Add<UMaterialExpressionTextureObjectParameter>();
		Map->ParameterName = TEXT("Glass");
		Map->Texture = Picture(TEXT("/iris/iris.webp"));
		K.In(N, TEXT("Glass"), Map);
		K.In(N, TEXT("Uv"), K.Add<UMaterialExpressionTextureCoordinate>());
		K.In(N, TEXT("ToSun"), K.Vector(TEXT("ToSun"), FLinearColor(-.251f, -.271f, .929f)));
		K.M->GetEditorOnlyData()->EmissiveColor.Connect(0, N);
		K.Done();
	}
	Grid(TEXT("SM_Water"), 128, 128); // fine enough for the waves of the simulation to move it
	Grid(TEXT("SM_Waves"), 96, 240);
	UE_LOG(LogAlImport, Display, TEXT("Water, lens and exposure built"));
}
