// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class RPGCore : ModuleRules
{
	public RPGCore(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;

        PublicIncludePaths.AddRange(
			new string[] {
				// ... add public include paths required here ...
			}
			);
				
		
		PrivateIncludePaths.AddRange(
			new string[] {
				// ... add other private include paths required here ...
			}
			);
			
		
		PublicDependencyModuleNames.AddRange(
			new string[]
			{
				"Core",
                "EnhancedInput",
                "InputCore",
                "UMG",
                "DeveloperSettings",
                "AIModule",
                "StateTreeModule",
                "WorldConditions",
                "GameplayStateTreeModule",
                "GameplayTags",
                "NavigationSystem",
                "GameplayAbilities",
                "GameplayTasks",
                "Chooser",
				"RPGFlow",
				// ... add other public dependencies that you statically link with here ...
			}
			);


        PrivateDependencyModuleNames.AddRange(
			new string[]
			{
				"CoreUObject",
				"Engine",
				"Slate",
				"SlateCore",
				// ... add private dependencies that you statically link with here ...	
			}
			);
		
		
		DynamicallyLoadedModuleNames.AddRange(
			new string[]
			{
				// ... add any modules that your module loads dynamically here ...
			}
			);
	}
}
