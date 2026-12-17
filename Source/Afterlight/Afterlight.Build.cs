using System.IO;
using UnrealBuildTool;

public class Afterlight : ModuleRules
{
	public Afterlight(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		bUseUnity = false;
		PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput", "DeveloperSettings" });
		PrivateDependencyModuleNames.AddRange(new[] { "ApplicationCore", "Slate", "SlateCore", "RenderCore", "RHI", "Projects", "Niagara", "PhysicsCore", "Json", "ImageCore", "AudioMixer", "AnimationCore", "Renderer" });
		// NVIDIA's plugin is not in the repository: without it the game draws with the engine's own upscaler.
		bool bDlss = Target.Platform == UnrealTargetPlatform.Win64 && Directory.Exists(Path.Combine(ModuleDirectory, "../../Plugins/DLSS"));
		PrivateDefinitions.Add("AL_DLSS=" + (bDlss ? 1 : 0));
		if (bDlss) PrivateDependencyModuleNames.Add("DLSSBlueprint");
	}
}
