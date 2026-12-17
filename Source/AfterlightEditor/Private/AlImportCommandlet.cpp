#include "AlImportCommandlet.h"
#include "AlImportShared.h"

#include "Async/ParallelFor.h"
#include "AssetCompilingManager.h"
#include "Dom/JsonObject.h"
#include "Engine/Texture2D.h"
#include "Engine/VolumeTexture.h"
#include "HAL/FileManager.h"
#include "ImageUtils.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonReader.h"
#include "Serialization/JsonSerializer.h"
#include "ShaderCompiler.h"
#include "Factories/SoundFactory.h"
#include "Sound/SoundWave.h"
#include "UObject/UObjectGlobals.h"

DEFINE_LOG_CATEGORY(LogAlImport);

using namespace AlImport;

UAlImportCommandlet::UAlImportCommandlet()
{
	IsClient = false;
	IsServer = false;
	IsEditor = true;
	LogToConsole = true;
}

int32 UAlImportCommandlet::Main(const FString& Params)
{
	TArray<FString> Tokens, Switches;
	TMap<FString, FString> Named;
	ParseCommandLine(*Params, Tokens, Switches, Named);
	Source = Named.FindRef(TEXT("source"));
	TArray<FString> Steps, Only;
	Named.FindRef(TEXT("steps")).ParseIntoArray(Steps, TEXT(","));
	Named.FindRef(TEXT("only")).ParseIntoArray(Only, TEXT(","));
	auto Wanted = [&](const TCHAR* S) { return Only.IsEmpty() || Only.Contains(S); };
	const double Start = FPlatformTime::Seconds();

	if (Steps.Contains(TEXT("textures"))) ImportTextures(Only);
	if (Steps.Contains(TEXT("masters"))) BuildMasters();
	if (Steps.Contains(TEXT("materials")))
		for (const TCHAR* S : Sections) if (Wanted(S)) ImportMaterials(S);
	if (Steps.Contains(TEXT("meshes")))
		for (const TCHAR* S : Sections) if (Wanted(S)) ImportMeshes(S);
	if (Steps.Contains(TEXT("solids")))
		for (const TCHAR* S : Sections) if (Wanted(S)) ImportMeshes(S, true);
	if (Steps.Contains(TEXT("cloth")))
		for (const TCHAR* S : Sections) if (Wanted(S)) ImportCloth(S);
	if (Steps.Contains(TEXT("world"))) BuildWorldAssets();
	if (Steps.Contains(TEXT("sounds"))) ImportSounds();
	if (Steps.Contains(TEXT("level"))) BuildLevel();

	FAssetCompilingManager::Get().FinishAllCompilation();
	if (GShaderCompilingManager) GShaderCompilingManager->FinishAllCompilation();
	UE_LOG(LogAlImport, Display, TEXT("Done in %.0f s"), FPlatformTime::Seconds() - Start);
	return 0;
}

/** Everything tools/sounds.js made; what carries on is marked to loop. */
void UAlImportCommandlet::ImportSounds()
{
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *(Source / TEXT("sounds/*.wav")), true, false);
	for (const FString& File : Files)
	{
		TArray<uint8> Data;
		if (!FFileHelper::LoadFileToArray(Data, *(Source / TEXT("sounds") / File))) continue;
		const FString Name = FPaths::GetBaseFilename(File);
		UPackage* Package = CreatePackage(*FString::Printf(TEXT("%s/Sounds/%s"), Home, *Name));
		Package->FullyLoad();
		USoundFactory* Factory = NewObject<USoundFactory>();
		Factory->bAutoCreateCue = false;
		Factory->SuppressImportDialogs();
		const uint8* Start = Data.GetData();
		USoundWave* Wave = Cast<USoundWave>(Factory->FactoryCreateBinary(USoundWave::StaticClass(), Package, *Name, RF_Public | RF_Standalone, nullptr, TEXT("wav"), Start, Start + Data.Num(), GWarn));
		if (!Wave)
		{
			UE_LOG(LogAlImport, Error, TEXT("Sound %s failed"), *Name);
			continue;
		}
		Wave->bLooping = Name.StartsWith(TEXT("bed_")) || Name == TEXT("one_radio");
		Wave->VirtualizationMode = Wave->bLooping ? EVirtualizationMode::PlayWhenSilent : EVirtualizationMode::Disabled;
		Save(Wave);
	}
	UE_LOG(LogAlImport, Display, TEXT("%d sounds"), Files.Num());
}

TSharedPtr<FJsonObject> UAlImportCommandlet::LoadJson(const FString& Path) const
{
	FString Text;
	TSharedPtr<FJsonObject> Json;
	if (!FFileHelper::LoadFileToString(Text, *Path) || !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text), Json))
		UE_LOG(LogAlImport, Fatal, TEXT("Cannot read %s"), *Path);
	return Json;
}

/** "/surface/paint-n.webp" is /Game/Afterlight/Textures/T_surface_paint_n. */
UTexture* UAlImportCommandlet::Picture(const FString& WebPath) const
{
	if (WebPath.IsEmpty()) return nullptr;
	FString Name = FPaths::GetBaseFilename(WebPath, false);
	Name.RemoveFromStart(TEXT("/"));
	Name.ReplaceCharInline('/', '_');
	Name.ReplaceCharInline('-', '_');
	UTexture* Found = Load<UTexture>(FString::Printf(TEXT("%s/Textures/T_%s"), Home, *Name));
	if (!Found) UE_LOG(LogAlImport, Warning, TEXT("No picture %s"), *WebPath);
	return Found;
}

void UAlImportCommandlet::ImportTextures(const TArray<FString>& Only)
{
	TArray<FString> Files;
	IFileManager::Get().FindFiles(Files, *(Source / TEXT("textures/*.png")), true, false);
	int32 Count = 0;
	for (const FString& File : Files)
	{
		const FString Base = FPaths::GetBaseFilename(File);
		// "-only=passage" takes the pictures whose names start that way.
		if (!Only.IsEmpty() && !Only.ContainsByPredicate([&](const FString& O) { return Base.StartsWith(O); })) continue;
		// Light the web build baked: Lumen works it out.
		if (Base.Contains(TEXT("_lighting_")) || Base.StartsWith(TEXT("light_"))) continue;
		FImage Image;
		if (!FImageUtils::LoadImage(*(Source / TEXT("textures") / File), Image)) { UE_LOG(LogAlImport, Warning, TEXT("Cannot read %s"), *File); continue; }
		UTexture2D* Texture = Make<UTexture2D>(FString::Printf(TEXT("%s/Textures/T_%s"), Home, *Base));
		const bool bData = Base.EndsWith(TEXT("_n")) || Base == TEXT("noise") || Base == TEXT("theatre_stratus") || Base == TEXT("surface_traces") || Base == TEXT("marees_weathering") || Base == TEXT("marees_shoredrop");
		Texture->PreEditChange(nullptr);
		Image.ChangeFormat(ERawImageFormat::BGRA8, bData ? EGammaSpace::Linear : EGammaSpace::sRGB);
		Texture->Source.Init(Image);
		Texture->SRGB = !bData;
		Texture->CompressionSettings = Base == TEXT("noise") ? TC_VectorDisplacementmap : TC_BC7;
		Texture->MipGenSettings = TMGS_SimpleAverage;
		Texture->AddressX = Texture->AddressY = TA_Wrap;
		Texture->NeverStream = true; // the surfaces sample with their own footprints, which the streamer cannot see
		Texture->PostEditChange();
		Save(Texture);
		if (++Count % 50 == 0)
		{
			FAssetCompilingManager::Get().FinishAllCompilation();
			CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
			UE_LOG(LogAlImport, Display, TEXT("%d pictures"), Count);
		}
	}
	// The block of stone the second hall's marbles are cut from, 80 cells a side, resampled to a power of two.
	TArray<uint8> Raw;
	if (FFileHelper::LoadFileToArray(Raw, *(Source / TEXT("capture/export/textures/mineral_17.bin"))) && Raw.Num() == 80 * 80 * 80 * 4)
	{
		constexpr int32 N = 128;
		TArray64<uint8> Out;
		Out.SetNumUninitialized(int64(N) * N * N * 4);
		auto At = [&](int32 X, int32 Y, int32 Z, int32 C) { return float(Raw[(((Z % 80) * 80 + Y % 80) * 80 + X % 80) * 4 + C]); };
		ParallelFor(N, [&](int32 Z)
		{
			for (int32 Y = 0; Y < N; ++Y)
				for (int32 X = 0; X < N; ++X)
				{
					const FVector3f P((X + .5f) * 80 / N - .5f + 80, (Y + .5f) * 80 / N - .5f + 80, (Z + .5f) * 80 / N - .5f + 80);
					const int32 I = FMath::FloorToInt(P.X), J = FMath::FloorToInt(P.Y), K = FMath::FloorToInt(P.Z);
					const FVector3f F(P.X - I, P.Y - J, P.Z - K);
					for (int32 C = 0; C < 4; ++C)
					{
						float V = 0;
						for (int32 Corner = 0; Corner < 8; ++Corner)
							V += At(I + (Corner & 1), J + ((Corner >> 1) & 1), K + (Corner >> 2), C) * ((Corner & 1) ? F.X : 1 - F.X) * ((Corner & 2) ? F.Y : 1 - F.Y) * ((Corner & 4) ? F.Z : 1 - F.Z);
						Out[((int64(Z) * N + Y) * N + X) * 4 + (C == 0 ? 2 : C == 2 ? 0 : C)] = uint8(FMath::Clamp(V + .5f, 0.f, 255.f));
					}
				}
		});
		UVolumeTexture* Stone = Make<UVolumeTexture>(FString(Home) + TEXT("/Textures/T_mineral"));
		Stone->PreEditChange(nullptr);
		Stone->Source.Init(N, N, N, 1, TSF_BGRA8, Out.GetData());
		Stone->SRGB = false;
		Stone->CompressionSettings = TC_VectorDisplacementmap;
		Stone->MipGenSettings = TMGS_SimpleAverage;
		Stone->NeverStream = true;
		Stone->PostEditChange();
		Save(Stone);
	}
	else UE_LOG(LogAlImport, Warning, TEXT("No mineral block"));
	UE_LOG(LogAlImport, Display, TEXT("%d pictures imported"), Count);
}
