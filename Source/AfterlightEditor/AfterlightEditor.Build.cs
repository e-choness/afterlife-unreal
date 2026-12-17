using UnrealBuildTool;

public class AfterlightEditor : ModuleRules
{
	public AfterlightEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		bUseUnity = false;
		PrivateDependencyModuleNames.AddRange(new[]
		{
			"Core", "CoreUObject", "Engine", "UnrealEd", "Json", "ImageCore", "ImageWrapper", "AssetRegistry", "MeshDescription", "StaticMeshDescription",
			"MaterialEditor", "RenderCore", "RHI", "PhysicsCore", "Afterlight", "Niagara", "AudioEditor",
			"SkeletalMeshUtilitiesCommon", "ClothingSystemRuntimeCommon", "NeDO", "NeDOEditor"
		});
	}
}
