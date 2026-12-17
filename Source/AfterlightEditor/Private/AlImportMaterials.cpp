#include "AlImportCommandlet.h"
#include "AlImportShared.h"

#include "Dom/JsonObject.h"
#include "Engine/Texture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Engine/VolumeTexture.h"
#include "MaterialShared.h"
#include "Materials/Material.h"
#include "Materials/MaterialExpressionCollectionParameter.h"
#include "Materials/MaterialExpressionCustom.h"
#include "Materials/MaterialExpressionMultiply.h"
#include "Materials/MaterialExpressionOneMinus.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionTextureCoordinate.h"
#include "Materials/MaterialExpressionTextureObjectParameter.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialExpressionVertexColor.h"
#include "Materials/MaterialExpressionWorldPosition.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Materials/MaterialParameterCollection.h"
#include "RHIShaderPlatform.h"
#include "ShaderCompiler.h"

using namespace AlImport;

void AlImport::Compile(UMaterial* M)
{
	// Saving does not wait for shaders, and the engine compiles them on demand: ask for all of them, now.
	M->ForceRecompileForRendering(EMaterialShaderPrecompileMode::Synchronous);
	if (GShaderCompilingManager) GShaderCompilingManager->FinishAllCompilation();
	FMaterialResource* Resource = M->GetMaterialResource(GMaxRHIShaderPlatform);
	if (!Resource) { UE_LOG(LogAlImport, Error, TEXT("%s: nothing to compile for this GPU"), *M->GetName()); return; }
	Resource->FinishCompilation();
	for (const FString& Error : Resource->GetCompileErrors()) UE_LOG(LogAlImport, Error, TEXT("%s: %s"), *M->GetName(), *Error.Left(1500));
	UE_LOG(LogAlImport, Display, TEXT("%s: %s"), *M->GetName(), Resource->IsGameThreadShaderMapComplete() ? TEXT("compiled") : TEXT("NOT COMPILED"));
}

namespace
{
struct FGraph
{
	UMaterial* Material;
	template <class T> T* Add()
	{
		T* E = NewObject<T>(Material);
		E->Material = Material;
		Material->GetExpressionCollection().AddExpression(E);
		return E;
	}
};

/** The hall names its materials; this is what the web build's shader does with each family of props. */
int32 PropFamily(const FString& Name)
{
	static const TMap<FString, int32> Families = {
		{ TEXT("polyfilm"), 1 }, { TEXT("litter-polyfilm"), 1 }, { TEXT("castEnamel"), 2 }, { TEXT("litter-kraft"), 3 }, { TEXT("metal"), 4 }, { TEXT("plastic"), 5 }, { TEXT("gloss"), 6 },
		{ TEXT("matte"), 7 }, { TEXT("litter-packaging"), 8 }, { TEXT("litter-film"), 9 }, { TEXT("litter-rags"), 10 }, { TEXT("fabric"), 14 }, { TEXT("squat-fabric"), 10 },
		{ TEXT("poolprops-canvas"), 10 }, { TEXT("gallery-lin"), 10 }, { TEXT("squat-rug"), 10 }, { TEXT("iron"), 11 }, { TEXT("rust"), 11 }, { TEXT("annex-steel"), 11 }, { TEXT("annex-enamel"), 11 },
		{ TEXT("litter-papers"), 12 }, { TEXT("recepPapier"), 12 }, { TEXT("annex-papers"), 12 }, { TEXT("infirmary-forms"), 12 }, { TEXT("poolprops-tickets"), 12 }, { TEXT("squat-printed"), 12 },
		{ TEXT("infirmary-fieldbook"), 12 }, { TEXT("squat-hide"), 13 } };
	const int32* Found = Families.Find(Name);
	return Found ? *Found : 0;
}

/** What the running game changes for every surface at once. */
const TCHAR* WorldValues[] = { TEXT("PowerSecond"), TEXT("PowerTheatre"), TEXT("PowerMarees"), TEXT("PowerNocturne"), TEXT("Neon"), TEXT("Arcade"), TEXT("Rain"), TEXT("Daylight"), TEXT("Cover") };
}

/** One master: every input of the surface, a Custom node that holds it, and its results. */
UMaterial* UAlImportCommandlet::BuildMaster(const FString& Name, const FString& Body, const FString& Include, bool bTranslucent, bool bRolls)
{
	UMaterial* M = Make<UMaterial>(FString::Printf(TEXT("%s/Materials/%s"), Home, *Name));
	M->PreEditChange(nullptr);
	M->GetExpressionCollection().Empty();
	FGraph G{ M };
	auto* Node = G.Add<UMaterialExpressionCustom>();
	Node->MaterialExpressionEditorX = 400;
	Node->Description = Name;
	Node->Code = FString::Printf(TEXT("// The included body ends with its own return: without that word here, the engine would add one.\n#include \"/Afterlight/Main/%s.ush\"\n"), *Body);
	Node->IncludeFilePaths = { FString::Printf(TEXT("/Afterlight/%s.ush"), *Include) };
	Node->OutputType = CMOT_Float3;
	Node->Inputs.Reset();
	Node->AdditionalOutputs.Reset();
	int32 Row = -1200;
	auto Input = [&](const TCHAR* InputName, UMaterialExpression* E, int32 Out = 0)
	{
		E->MaterialExpressionEditorY = Row += 40;
		FCustomInput& In = Node->Inputs.AddDefaulted_GetRef();
		In.InputName = InputName;
		In.Input.Connect(Out, E);
	};
	for (int32 Uv = 0; Uv < 4; ++Uv)
	{
		auto* E = G.Add<UMaterialExpressionTextureCoordinate>();
		E->CoordinateIndex = Uv;
		Input(*FString::Printf(TEXT("UV%d"), Uv), E);
	}
	{
		// Colour and alpha are separate outputs of the node.
		auto* E = G.Add<UMaterialExpressionVertexColor>();
		Input(TEXT("VColor"), E, 0);
		Input(TEXT("VAlpha"), E, 4);
	}
	auto Scalar = [&](const TCHAR* P, float Default)
	{
		auto* E = G.Add<UMaterialExpressionScalarParameter>();
		E->ParameterName = P;
		E->DefaultValue = Default;
		Input(P, E);
	};
	// How far a fixture is switched off, kept with each piece: 0 leaves it burning.
	UMaterialExpressionOneMinus* Lit = nullptr;
	auto Shared = [&](const TCHAR* InputName, const TCHAR* P)
	{
		auto* E = G.Add<UMaterialExpressionCollectionParameter>();
		E->Collection = World;
		E->ParameterName = P;
		E->ParameterId = World->GetParameterId(P);
		if (!FString(InputName).StartsWith(TEXT("Power"))) return Input(InputName, E);
		if (!Lit)
		{
			auto* Off = G.Add<UMaterialExpressionScalarParameter>();
			Off->ParameterName = TEXT("SwitchedOff");
			Off->DefaultValue = 0;
			Off->bUseCustomPrimitiveData = true;
			Off->PrimitiveDataIndex = 0;
			Lit = G.Add<UMaterialExpressionOneMinus>();
			Lit->Input.Connect(0, Off);
		}
		auto* Times = G.Add<UMaterialExpressionMultiply>();
		Times->A.Connect(0, E);
		Times->B.Connect(0, Lit);
		Input(InputName, Times);
	};
	UTexture* White = LoadObject<UTexture>(nullptr, TEXT("/Engine/EngineResources/WhiteSquareTexture.WhiteSquareTexture"));
	auto Texture = [&](const TCHAR* P, UTexture* Default, EMaterialSamplerType Type)
	{
		auto* E = G.Add<UMaterialExpressionTextureObjectParameter>();
		E->ParameterName = P;
		E->Texture = Default ? Default : White;
		E->SamplerType = Type;
		Input(P, E);
	};
	Texture(TEXT("Art"), Picture(TEXT("/surface/paint.webp")), SAMPLERTYPE_Color);
	Texture(TEXT("Noise"), Picture(TEXT("/noise.webp")), SAMPLERTYPE_LinearColor);
	if (Body != TEXT("Clear")) Texture(TEXT("Relief"), Picture(TEXT("/surface/paint-n.webp")), SAMPLERTYPE_LinearColor);
	for (const TCHAR* P : { TEXT("HasArt"), TEXT("HasRelief"), TEXT("Cut"), TEXT("Kind") }) Scalar(P, 0);
	if (Body == TEXT("Hall") || Body == TEXT("Clear"))
	{
		Scalar(TEXT("Surface"), Body == TEXT("Clear") ? -1 : 0);
		Scalar(TEXT("Rough0"), .5f);
		Scalar(TEXT("Metal0"), 0);
		Scalar(TEXT("Opacity0"), 1);
	}
	if (Body == TEXT("Hall"))
	{
		Texture(TEXT("Micro"), Picture(TEXT("/surface/paint-n.webp")), SAMPLERTYPE_LinearColor);
		Texture(TEXT("Bleed"), Picture(TEXT("/surface/plaster.webp")), SAMPLERTYPE_Color);
		Texture(TEXT("Weather"), Picture(TEXT("/surface/weather.webp")), SAMPLERTYPE_Color);
		Texture(TEXT("WeatherN"), Picture(TEXT("/surface/weather-n.webp")), SAMPLERTYPE_LinearColor);
		Texture(TEXT("Traces"), Picture(TEXT("/surface/traces.webp")), SAMPLERTYPE_LinearColor);
		for (const TCHAR* P : { TEXT("Bump"), TEXT("Family"), TEXT("Soft"), TEXT("Finished"), TEXT("Loose"), TEXT("Outside"), TEXT("Fade") }) Scalar(P, 0);
	}
	if (Body == TEXT("Second"))
	{
		Texture(TEXT("Mineral"), Picture(TEXT("/mineral.webp")), SAMPLERTYPE_LinearColor);
		Shared(TEXT("Power"), TEXT("PowerSecond"));
		Shared(TEXT("Daylight"), TEXT("Daylight"));
	}
	if (Body == TEXT("Theatre"))
	{
		Texture(TEXT("Decay"), Picture(TEXT("/theatre/decay.webp")), SAMPLERTYPE_Color);
		Texture(TEXT("DecayN"), Picture(TEXT("/theatre/decay-n.webp")), SAMPLERTYPE_LinearColor);
		Scalar(TEXT("Room"), 2);
		Shared(TEXT("Power"), TEXT("PowerTheatre"));
		for (const TCHAR* Put : { TEXT("Unlit"), TEXT("Unlit2") })
		{
			auto* Unlit = G.Add<UMaterialExpressionCollectionParameter>();
			Unlit->Collection = World;
			Unlit->ParameterName = Put;
			Unlit->ParameterId = World->GetParameterId(Put);
			Input(Put, Unlit);
		}
	}
	if (Body == TEXT("Worn"))
	{
		Texture(TEXT("Weathering"), Picture(TEXT("/marees/weathering.webp")), SAMPLERTYPE_LinearColor);
		Texture(TEXT("RainTop"), Load<UTextureRenderTarget2D>(FString(Home) + TEXT("/World/RT_RainTop")), SAMPLERTYPE_LinearColor);
		auto* Area = G.Add<UMaterialExpressionVectorParameter>();
		Area->ParameterName = TEXT("RainArea");
		Area->DefaultValue = FLinearColor(29, -188, 84, 60); // centre x and z, width, and how high the rain starts (metres)
		Input(TEXT("RainPlace"), Area, 0);
		Input(TEXT("RainHeight"), Area, 4);
		for (const TCHAR* P : { TEXT("Indoor"), TEXT("Survey"), TEXT("PhotoTiles") }) Scalar(P, 0);
		Shared(TEXT("Power"), TEXT("PowerMarees"));
		Shared(TEXT("PowerNight"), TEXT("PowerNocturne"));
		Shared(TEXT("Neon"), TEXT("Neon"));
		Shared(TEXT("Arcade"), TEXT("Arcade"));
		Shared(TEXT("Rain"), TEXT("Rain"));
	}
	if (Body == TEXT("Clear")) Shared(TEXT("Power"), TEXT("PowerSecond"));
	auto Output = [&](const TCHAR* OutputName, ECustomMaterialOutputType Type)
	{
		FCustomOutput& Out = Node->AdditionalOutputs.AddDefaulted_GetRef();
		Out.OutputName = OutputName;
		Out.OutputType = Type;
	};
	Output(TEXT("Normal"), CMOT_Float3);
	Output(TEXT("Rough"), CMOT_Float1);
	Output(TEXT("Metal"), CMOT_Float1);
	Output(TEXT("Occ"), CMOT_Float1);
	Output(TEXT("Spec"), CMOT_Float1);
	Output(TEXT("Mask"), CMOT_Float1);
	Output(TEXT("Glow"), CMOT_Float3);
	Output(TEXT("Under"), CMOT_Float3);
	Node->RebuildOutputs();

	UMaterialEditorOnlyData* Results = M->GetEditorOnlyData();
	Results->BaseColor.Connect(0, Node);
	Results->Normal.Connect(1, Node);
	Results->Roughness.Connect(2, Node);
	Results->Metallic.Connect(3, Node);
	Results->AmbientOcclusion.Connect(4, Node);
	Results->Specular.Connect(5, Node);
	if (bTranslucent) Results->Opacity.Connect(6, Node);
	else Results->OpacityMask.Connect(6, Node);
	Results->EmissiveColor.Connect(7, Node);
	Results->SubsurfaceColor.Connect(8, Node);
	if (bRolls)
	{
		M->MaxWorldPositionOffsetDisplacement = 2200; // the slats travel this far from where they were rolled up
		auto* Roll = G.Add<UMaterialExpressionCustom>();
		Roll->Description = TEXT("Roll");
		Roll->Code = TEXT("// The included body ends with its own return.\n#include \"/Afterlight/Main/CoverRoll.ush\"\n");
		Roll->OutputType = CMOT_Float3;
		Roll->Inputs.Reset();
		auto Feed = [&](const TCHAR* InputName, UMaterialExpression* E)
		{
			FCustomInput& In = Roll->Inputs.AddDefaulted_GetRef();
			In.InputName = InputName;
			In.Input.Connect(0, E);
		};
		auto* Where = G.Add<UMaterialExpressionWorldPosition>();
		Where->WorldPositionShaderOffset = WPT_ExcludeAllShaderOffsets;
		Feed(TEXT("Where"), Where);
		auto* Cover = G.Add<UMaterialExpressionCollectionParameter>();
		Cover->Collection = World;
		Cover->ParameterName = TEXT("Cover");
		Cover->ParameterId = World->GetParameterId(TEXT("Cover"));
		Feed(TEXT("Cover"), Cover);
		auto* Which = G.Add<UMaterialExpressionScalarParameter>();
		Which->ParameterName = TEXT("Kind");
		Feed(TEXT("Kind"), Which);
		Results->WorldPositionOffset.Connect(0, Roll);
	}
	M->bTangentSpaceNormal = false;
	M->TwoSided = bTranslucent;
	M->BlendMode = bTranslucent ? BLEND_Translucent : BLEND_Opaque;
	M->OpacityMaskClipValue = .5f;
	if (bTranslucent)
	{
		M->TranslucencyLightingMode = TLM_SurfacePerPixelLighting;
		M->bScreenSpaceReflections = true;
	}
	M->bUsedWithNanite = true;
	M->bUsedWithInstancedStaticMeshes = true;
	M->bUsedWithSkeletalMesh = M->bUsedWithClothing = true; // fabric that NeDO moves
	M->PostEditChange();
	Compile(M);
	Save(M);
	return M;
}

void UAlImportCommandlet::BuildMasters()
{
	World = Make<UMaterialParameterCollection>(FString(Home) + TEXT("/World/MPC_World"));
	for (const TCHAR* Value : WorldValues)
	{
		if (World->ScalarParameters.ContainsByPredicate([&](const FCollectionScalarParameter& P) { return P.ParameterName == Value; })) continue;
		FCollectionScalarParameter& P = World->ScalarParameters.AddDefaulted_GetRef();
		P.ParameterName = Value;
		P.DefaultValue = FString(Value) == TEXT("Cover") ? 0 : 1; // rolled up
	}
	for (const FName Put : { FName("Unlit"), FName("Unlit2") })
	{
		if (World->GetVectorParameterByName(Put)) continue;
		FCollectionVectorParameter& P = World->VectorParameters.AddDefaulted_GetRef();
		P.ParameterName = Put;
		P.DefaultValue = FLinearColor(0, 0, 0, 0);
	}
	World->PostEditChange();
	Save(World);
	auto* Rain = Make<UTextureRenderTarget2D>(FString(Home) + TEXT("/World/RT_RainTop"));
	Rain->RenderTargetFormat = RTF_R32f;
	Rain->ClearColor = FLinearColor::Black;
	Rain->AddressX = Rain->AddressY = TA_Clamp;
	Rain->InitAutoFormat(2048, 2048);
	Save(Rain);
	BuildMaster(TEXT("M_Hall"), TEXT("Hall"), TEXT("AfterlightHall"), false);
	BuildMaster(TEXT("M_Second"), TEXT("Second"), TEXT("AfterlightSecond"), false);
	BuildMaster(TEXT("M_Theatre"), TEXT("Theatre"), TEXT("AfterlightTheatre"), false);
	BuildMaster(TEXT("M_Cover"), TEXT("Theatre"), TEXT("AfterlightTheatre"), false, true);
	BuildMaster(TEXT("M_Worn"), TEXT("Worn"), TEXT("AfterlightWorn"), false);
	BuildMaster(TEXT("M_Clear"), TEXT("Clear"), TEXT("AfterlightCommon"), true);
	UE_LOG(LogAlImport, Display, TEXT("Masters built"));
}

void UAlImportCommandlet::ImportMaterials(const FString& Section)
{
	const TSharedPtr<FJsonObject> Json = LoadJson(Source / TEXT("meshes") / Section + TEXT(".json"));
	const bool bHall = Section == TEXT("hall");
	const TCHAR* Solid = bHall ? TEXT("M_Hall") : Section == TEXT("second") ? TEXT("M_Second") : Section == TEXT("theatre") ? TEXT("M_Theatre") : TEXT("M_Worn");
	UMaterial* Opaque = Load<UMaterial>(FString::Printf(TEXT("%s/Materials/%s"), Home, Solid));
	UMaterial* Clear = Load<UMaterial>(FString(Home) + TEXT("/Materials/M_Clear"));
	UMaterial* Cover = Load<UMaterial>(FString(Home) + TEXT("/Materials/M_Cover"));
	check(Opaque && Clear && Cover);
	int32 Count = 0;
	for (const TSharedPtr<FJsonValue>& Value : Json->GetArrayField(TEXT("materials")))
	{
		const TSharedPtr<FJsonObject> D = Value->AsObject();
		const int32 Id = D->GetIntegerField(TEXT("id"));
		const int32 Kind = bHall ? 0 : D->GetIntegerField(TEXT("kind"));
		const int32 Surface = bHall ? D->GetIntegerField(TEXT("surface")) : 0;
		const FString Name = bHall ? D->GetStringField(TEXT("name")) : FString();
		const bool bTransparent = D->GetBoolField(TEXT("transparent"));
		// Paint, stains and paper fade into the wall through a dithered mask; only real glass and film blend.
		const bool bFade = bHall && bTransparent && (Surface == 4 || Surface == 11 || Surface == 9 || (Surface == 0 && Name != TEXT("litter-clear")));
		const bool bClear = bHall ? (bTransparent && !bFade) || Surface == 2 : bTransparent || Kind == 19;
		const double Cut = D->GetNumberField(TEXT("cut"));
		auto* MI = Make<UMaterialInstanceConstant>(FString::Printf(TEXT("%s/Materials/%s/MI_%s_%03d"), Home, *Section, *Section, Id));
		MI->PreEditChange(nullptr);
		MI->ClearParameterValuesEditorOnly();
		MI->SetParentEditorOnly(bClear ? Clear : Section == TEXT("theatre") && (Kind == 32 || Kind == 34) ? Cover : Opaque);
		auto Scalar = [&](const TCHAR* P, double V) { MI->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(P), float(V)); };
		auto Texture = [&](const TCHAR* P, UTexture* T) { if (T) MI->SetTextureParameterValueEditorOnly(FMaterialParameterInfo(P), T); };
		FString Map, NormalMap;
		D->TryGetStringField(TEXT("map"), Map);
		D->TryGetStringField(TEXT("normalMap"), NormalMap);
		UTexture* Art = Picture(Map);
		UTexture* Relief = Picture(NormalMap);
		Texture(TEXT("Art"), Art);
		Scalar(TEXT("HasArt"), Art ? 1 : 0);
		if (!bClear)
		{
			Texture(TEXT("Relief"), Relief);
			Scalar(TEXT("HasRelief"), Relief ? 1 : 0);
			Scalar(TEXT("Cut"), Cut);
		}
		Scalar(TEXT("Kind"), Kind);
		const bool bLeaf = Kind == 17 || Surface == 3;
		if (bHall)
		{
			const int32 Family = PropFamily(Name);
			Scalar(TEXT("Surface"), Surface);
			Scalar(TEXT("Rough0"), D->GetNumberField(TEXT("rough")));
			Scalar(TEXT("Metal0"), D->GetNumberField(TEXT("metal")));
			Scalar(TEXT("Opacity0"), bTransparent || Surface == 2 ? D->GetNumberField(TEXT("opacity")) : 1);
			if (!bClear)
			{
				const bool bFinished = D->GetBoolField(TEXT("finished"));
				Scalar(TEXT("Bump"), D->GetNumberField(TEXT("bump")));
				Scalar(TEXT("Family"), Family);
				Scalar(TEXT("Soft"), Family == 1 || Family == 9 || Family == 10 || Family == 13 || Family == 14);
				Scalar(TEXT("Finished"), bFinished || Surface == 10);
				Scalar(TEXT("Loose"), !bFinished && (Name == TEXT("ivory") || Name == TEXT("lagoon") || Name == TEXT("tile") || Name == TEXT("gallery-faience")));
				Scalar(TEXT("Outside"), D->GetBoolField(TEXT("outside")));
				Scalar(TEXT("Fade"), bFade);
				if (Family == 9) Texture(TEXT("Micro"), Picture(TEXT("/surface/polyfilm-n.webp")));
				else if (Family == 10 || Family == 14) Texture(TEXT("Micro"), Picture(TEXT("/surface/fabric-n.webp")));
				else if (Family == 12) Texture(TEXT("Micro"), Picture(TEXT("/surface/paper-n.webp")));
				else if (Family >= 4) Texture(TEXT("Micro"), Picture(TEXT("/surface/hardware-n.webp")));
			}
		}
		else if (!bClear)
		{
			if (Section == TEXT("theatre")) Scalar(TEXT("Room"), D->GetIntegerField(TEXT("room")));
			if (Section == TEXT("gallery")) Scalar(TEXT("Indoor"), 1);
			if (Section == TEXT("nocturne"))
			{
				Scalar(TEXT("Indoor"), 1);
				Scalar(TEXT("Survey"), NormalMap.StartsWith(TEXT("/nocturne/")) && !NormalMap.Contains(TEXT("/arcade-")));
			}
			if (Section == TEXT("marees")) Scalar(TEXT("PhotoTiles"), Map == TEXT("/surface/tile.webp"));
		}
		FMaterialInstanceBasePropertyOverrides& O = MI->BasePropertyOverrides;
		O = FMaterialInstanceBasePropertyOverrides();
		if (!bClear)
		{
			O.bOverride_BlendMode = Cut > 0 || bFade;
			O.BlendMode = O.bOverride_BlendMode ? BLEND_Masked : BLEND_Opaque;
			O.bOverride_TwoSided = true;
			O.TwoSided = D->GetIntegerField(TEXT("side")) == 2;
			O.bOverride_ShadingModel = bLeaf || (!bHall && (Kind == 2 || Kind == 33));
			O.ShadingModel = O.bOverride_ShadingModel ? MSM_TwoSidedFoliage : MSM_DefaultLit;
		}
		MI->PostEditChange();
		Save(MI);
		++Count;
	}
	UE_LOG(LogAlImport, Display, TEXT("%s: %d materials"), *Section, Count);
}
