using UnrealBuildTool;

public class AfterlightEditorTarget : TargetRules
{
	public AfterlightEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.V8;
		IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_9;
		ExtraModuleNames.AddRange(new[] { "Afterlight", "AfterlightEditor" });
	}
}
