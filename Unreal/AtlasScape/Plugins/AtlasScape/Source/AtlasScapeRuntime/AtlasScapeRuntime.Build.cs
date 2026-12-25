using UnrealBuildTool;

public class AtlasScapeRuntime : ModuleRules
{
	public AtlasScapeRuntime(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PublicDependencyModuleNames.AddRange(new string[]
		{
			"Core", "CoreUObject", "Engine", "InputCore", "ProceduralMeshComponent", "AtlasScapeCore"
		});
		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"ImageWrapper", "Json", "HTTP"
		});
		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.AddRange(new string[] { "UnrealEd", "Slate", "SlateCore" });
		}
	}
}
