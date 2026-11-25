// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Input/NativeInputTags.h"
#include "GameplayTagsManager.h"
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInputTagNamespaceRedirects, "IronicRPG.RPGCore.InputTagNamespace.LegacyRedirects",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FInputTagNamespaceRedirects::RunTest(const FString&)
{
	const TArray<FString> Suffixes = { TEXT(""), TEXT(".NormalAttack"), TEXT(".NormalAttack_Heavy"), TEXT(".Ability_1"),
		TEXT(".Ability_2"), TEXT(".Ability_3"), TEXT(".Ability_4") };
	const FGameplayTag Root = Input_Root;
	TestEqual(TEXT("Native root is neutral and available outside ASC"), Root.GetTagName(), FName(TEXT("Input")));
	for (const auto& Suffix : Suffixes)
	{
		const auto Legacy = FGameplayTag::RequestGameplayTag(FName(*(TEXT("Ability.Input") + Suffix)), false);
		const auto Current = FGameplayTag::RequestGameplayTag(FName(*(TEXT("Input") + Suffix)), false);
		TestTrue(TEXT("New tag is registered"), Current.IsValid());
		TestTrue(TEXT("Every exact legacy name redirects to the new identity"), Legacy == Current);
		TestTrue(TEXT("Input consumer can match the common root"), Current.MatchesTag(Root));
		TestFalse(TEXT("Neutral input is outside the Ability hierarchy"), Current.MatchesTag(FGameplayTag::RequestGameplayTag(TEXT("Ability"))));
	}
	FGameplayTagContainer Dictionary;
	UGameplayTagsManager::Get().RequestAllGameplayTags(Dictionary, false);
	for (const auto& Tag : Dictionary)
	{ TestFalse(TEXT("Old native/config definitions are retired"), Tag.ToString().StartsWith(TEXT("Ability.Input"))); }
	return true;
}
#endif
