// Copyright Ironic Studio. All Rights Reserved.
using UnrealBuildTool;

public class ItemSystem : ModuleRules
{
	public ItemSystem(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		bUseUnity = false;

		PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine", "GameplayTags", "GameplayAbilities", "RPGCore", "SaveSystem" });
		PrivateDependencyModuleNames.Add("CharacterSystem");

		if (Target.bBuildEditor)
		{
			PrivateDependencyModuleNames.Add("AssetRegistry");
		}
	}
}
