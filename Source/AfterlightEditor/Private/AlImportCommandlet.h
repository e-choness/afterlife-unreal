#pragma once

#include "Commandlets/Commandlet.h"
#include "AlImportCommandlet.generated.h"

class FJsonObject;
class UMaterial;
class UMaterialInterface;
class UMaterialParameterCollection;
class UTexture;
class UStaticMesh;

/**
 * Builds the project's assets from the converted web build (tools/convert): textures, master materials and their
 * instances, Nanite meshes with their collision, and the level. tools/import.ps1 runs it.
 */
UCLASS()
class UAlImportCommandlet : public UCommandlet
{
	GENERATED_BODY()

public:
	UAlImportCommandlet();
	virtual int32 Main(const FString& Params) override;

private:
	void ImportTextures(const TArray<FString>& Only);
	void BuildMasters();
	void ImportMaterials(const FString& Section);
	void ImportMeshes(const FString& Section, bool bOnlySolids = false);
	void ImportCloth(const FString& Section);
	void BuildWorldAssets();
	void BuildLevel();
	void ImportSounds();

	UMaterial* BuildMaster(const FString& Name, const FString& Body, const FString& Include, bool bTranslucent, bool bRolls = false);
	TSharedPtr<FJsonObject> LoadJson(const FString& Path) const;
	UTexture* Picture(const FString& WebPath) const;

	FString Source;
	UPROPERTY() TObjectPtr<UMaterialParameterCollection> World;
};
