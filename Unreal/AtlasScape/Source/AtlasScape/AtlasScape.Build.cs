using UnrealBuildTool;

public class AtlasScape : ModuleRules
{
	public AtlasScape(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "AtlasScapeRuntime" });
	}
}
