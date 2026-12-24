using System.IO;
using UnrealBuildTool;

// The radio engine of the repository (Core/), compiled into the plugin.
public class AtlasScapeCore : ModuleRules
{
	public AtlasScapeCore(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.NoPCHs;
		bUseUnity = false;
		bEnableExceptions = true;
		CppCompileWarningSettings.ShadowVariableWarningLevel = WarningLevel.Off;
		PublicDependencyModuleNames.AddRange(new string[] { "Core" });

		// Core/ next to Unreal/ in the repository, or copied into the plugin.
		string Engine = Path.GetFullPath(Path.Combine(PluginDirectory, "Core"));
		if (!Directory.Exists(Engine))
		{
			Engine = Path.GetFullPath(Path.Combine(PluginDirectory, "..", "..", "..", "..", "Core"));
		}
		if (!File.Exists(Path.Combine(Engine, "src", "coverage.cpp")))
		{
			throw new BuildException("AtlasScape: the Core folder of the repository was not found. Copy it into " + PluginDirectory);
		}
		PrivateIncludePaths.Add(Engine);
		PrivateIncludePaths.Add(Path.Combine(Engine, "include"));
		PrivateDefinitions.Add("_USE_MATH_DEFINES=1");
	}
}
