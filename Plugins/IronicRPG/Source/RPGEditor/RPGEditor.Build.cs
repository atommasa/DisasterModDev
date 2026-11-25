// Copyright Epic Games, Inc. All Rights Reserved.

using UnrealBuildTool;

public class RPGEditor : ModuleRules
{
	public RPGEditor(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = ModuleRules.PCHUsageMode.UseExplicitOrSharedPCHs;
		// Keep file-local helpers isolated from other translation units.
		bUseUnity = false;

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
                "RPGCore",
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
                "InputCore",
                "PropertyEditor",
                "StructUtilsEditor",
                "StateTreeModule",
                "StateTreeEditorModule",
                "PropertyBindingUtils",
                "GameplayTags",
                "AIModule",
                "GameplayStateTreeModule",
                "UnrealEd",
                "AssetTools",
                "AssetRegistry",
                "DataValidation",
                "AdvancedPreviewScene",
                "KismetWidgets",
				"Kismet",
				"EditorStyle",
                "GraphEditor",
				"BlueprintGraph",
                "ContentBrowser",
                "ContentBrowserData",
                "ToolMenus",
                "GameplayAbilities",
				"RPGFlow",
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
