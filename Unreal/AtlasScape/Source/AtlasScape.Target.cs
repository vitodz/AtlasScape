using UnrealBuildTool;

public class AtlasScapeTarget : TargetRules
{
	public AtlasScapeTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.Latest;
		IncludeOrderVersion = EngineIncludeOrderVersion.Latest;
		ExtraModuleNames.Add("AtlasScape");
	}
}
