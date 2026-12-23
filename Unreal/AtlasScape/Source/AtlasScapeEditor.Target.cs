using UnrealBuildTool;

public class AtlasScapeEditorTarget : TargetRules
{
	public AtlasScapeEditorTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Editor;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("AtlasScape");
	}
}
