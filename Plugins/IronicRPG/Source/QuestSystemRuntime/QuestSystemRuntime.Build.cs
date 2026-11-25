using UnrealBuildTool;

public class QuestSystemRuntime : ModuleRules
{
    public QuestSystemRuntime(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "RPGCore", "NarrativeSystemRuntime" });
    }
}
