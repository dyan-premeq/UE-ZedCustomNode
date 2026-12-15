using UnrealBuildTool;

public class ZedCustomNode : ModuleRules
{
	public ZedCustomNode(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PrivateDependencyModuleNames.AddRange(new string[]
		{
			"Core",
			"CoreUObject",
			"Engine",
			"InputCore",
			"Slate",
			"SlateCore",
			"UnrealEd",
			"PropertyEditor",
			"ToolMenus",
			"GraphEditor",
			"RenderCore",
			"DirectoryWatcher",
			"Projects"
		});
	}
}
