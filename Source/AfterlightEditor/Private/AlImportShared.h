#pragma once

#include "CoreMinimal.h"
#include "Misc/PackageName.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "Engine/World.h"

DECLARE_LOG_CATEGORY_EXTERN(LogAlImport, Log, All);

namespace AlImport
{
/** Sections of the web build, in walking order. */
inline const TCHAR* Sections[] = { TEXT("hall"), TEXT("second"), TEXT("theatre"), TEXT("marees"), TEXT("nocturne"), TEXT("gallery") };
inline const TCHAR* Home = TEXT("/Game/Afterlight");

/** The asset at Path, for rebuilding, or a new one. */
template <class T> T* Make(const FString& Path)
{
	const FString Name = FPackageName::GetShortName(Path);
	UPackage* Package = CreatePackage(*Path);
	Package->FullyLoad();
	if (T* Old = FindObject<T>(Package, *Name)) return Old;
	return NewObject<T>(Package, *Name, RF_Public | RF_Standalone);
}
template <class T> T* Load(const FString& Path)
{
	return LoadObject<T>(nullptr, *(Path + TEXT(".") + FPackageName::GetShortName(Path)), nullptr, LOAD_NoWarn | LOAD_Quiet);
}
inline bool Save(UObject* Asset)
{
	UPackage* Package = Asset->GetPackage();
	Package->MarkPackageDirty();
	FSavePackageArgs Args;
	Args.TopLevelFlags = RF_Public | RF_Standalone;
	Args.SaveFlags = SAVE_NoError;
	const FString Extension = Asset->IsA<UWorld>() ? TEXT(".umap") : TEXT(".uasset");
	return UPackage::SavePackage(Package, Asset, *FPackageName::LongPackageNameToFilename(Package->GetName(), Extension), Args);
}
/** Compiles every shader of a material and logs what fails. */
void Compile(class UMaterial* Material);
/** Web metres (x right, y up, z towards the viewer) to Unreal's centimetres. */
inline FVector Place(double X, double Y, double Z) { return FVector(X, Z, Y) * 100.; }
}
