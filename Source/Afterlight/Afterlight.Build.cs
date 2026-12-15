using UnrealBuildTool;

public class Afterlight : ModuleRules
{
	public Afterlight(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		bUseUnity = false;
		PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput", "DeveloperSettings" });
		PrivateDependencyModuleNames.AddRange(new[] { "ApplicationCore", "Slate", "SlateCore", "RenderCore", "RHI", "Projects", "Niagara", "PhysicsCore", "Json", "ImageCore", "AudioMixer", "AnimationCore" });
	}
}
