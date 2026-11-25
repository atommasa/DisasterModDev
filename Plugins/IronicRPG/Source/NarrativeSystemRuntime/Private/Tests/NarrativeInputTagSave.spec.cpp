// Copyright Ironic Studio. All Rights Reserved.
// Integration coverage for shared input tags inside the existing SaveSystem envelope.
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "SaveGame/RPGSaveGame.h"
#include "Characters/CharacterDataTypes.h"
#include "Input/NativeInputTags.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#include "UObject/UnrealType.h"
#include "UObject/StrongObjectPtr.h"

namespace InputTagSaveTests
{
	bool ContainsOldName(const TArray<uint8>& Bytes)
	{
		const ANSICHAR* Name = "Ability.Input";
		constexpr int32 Length = 13;
		for (int32 Index = 0; Index + Length <= Bytes.Num(); ++Index)
		{ if (FMemory::Memcmp(Bytes.GetData() + Index, Name, Length) == 0) { return true; } }
		return false;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInputTagLegacySave, "IronicRPG.SaveSystem.InputTagNamespace.LegacyCharacterMapRoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FInputTagLegacySave::RunTest(const FString&)
{
	TStrongObjectPtr<URPGSaveGame> Original(NewObject<URPGSaveGame>());
	FCharacterSaveData Character;
	const FRPGId Ability(FName(TEXT("a2000")));
	const TArray<FString> Suffixes = { TEXT("NormalAttack"), TEXT("NormalAttack_Heavy"), TEXT("Ability_1"),
		TEXT("Ability_2"), TEXT("Ability_3"), TEXT("Ability_4") };
	const auto* NameProperty = FindFProperty<FNameProperty>(FGameplayTag::StaticStruct(), TEXT("TagName"));
	if (!TestNotNull(TEXT("Legacy serialized name field is available"), NameProperty)) { return false; }
	for (const auto& Suffix : Suffixes)
	{
		FGameplayTag Legacy;
		// Recreate bytes written by the old version without registering old tags or altering project redirects.
		NameProperty->SetPropertyValue_InContainer(&Legacy, FName(*(TEXT("Ability.Input.") + Suffix)));
		Character.EquippedAbilities.Add(Legacy, Ability);
	}
	Original->SaveModules.Add(TEXT("LegacyCharacter"), FInstancedStruct::Make<FCharacterSaveData>(Character));
	TArray<uint8> LegacyBytes;
	TestTrue(TEXT("Uses the real save-game envelope and serializer"), UGameplayStatics::SaveGameToMemory(Original.Get(), LegacyBytes));
	TestTrue(TEXT("The fixture actually contains old tag names"), InputTagSaveTests::ContainsOldName(LegacyBytes));
	TStrongObjectPtr<URPGSaveGame> Loaded(Cast<URPGSaveGame>(UGameplayStatics::LoadGameFromMemory(LegacyBytes)));
	if (!TestNotNull(TEXT("Legacy slot loads through the production memory loader"), Loaded.Get())) { return false; }
	const auto* Module = Loaded->SaveModules.Find(TEXT("LegacyCharacter"));
	if (!TestTrue(TEXT("Character struct identity is preserved"), Module && Module->GetScriptStruct() == FCharacterSaveData::StaticStruct()))
	{ return false; }
	const auto& Slots = Module->Get<FCharacterSaveData>().EquippedAbilities;
	TestEqual(TEXT("Every legacy key survives"), Slots.Num(), Suffixes.Num());
	for (const auto& Suffix : Suffixes)
	{
		const auto Current = FGameplayTag::RequestGameplayTag(FName(*(TEXT("Input.") + Suffix)));
		TestTrue(TEXT("Migrated map is rehashed and findable by new key"), Slots.Contains(Current));
		TestTrue(TEXT("Ability assignment is unchanged"), Slots.FindRef(Current) == Ability);
	}
	TArray<uint8> CurrentBytes;
	TestTrue(TEXT("Migrated slot can save again"), UGameplayStatics::SaveGameToMemory(Loaded.Get(), CurrentBytes));
	TestFalse(TEXT("New saves no longer store old input tag names"), InputTagSaveTests::ContainsOldName(CurrentBytes));
	return true;
}
#endif
