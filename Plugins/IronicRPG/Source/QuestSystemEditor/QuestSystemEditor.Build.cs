using UnrealBuildTool;

public class QuestSystemEditor : ModuleRules
{
    public QuestSystemEditor(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PrivateDependencyModuleNames.AddRange(new[] {
            "Core", "CoreUObject", "Engine", "QuestSystemRuntime", "NarrativeSystemRuntime", "RPGGraphEditor", "RPGCore",
            "UnrealEd", "AssetTools", "Kismet", "KismetCompiler", "BlueprintGraph",
            "GraphEditor", "Slate", "SlateCore", "KismetWidgets", "PropertyEditor", "InputCore", "ApplicationCore", "AssetRegistry"
        });
    }
}
