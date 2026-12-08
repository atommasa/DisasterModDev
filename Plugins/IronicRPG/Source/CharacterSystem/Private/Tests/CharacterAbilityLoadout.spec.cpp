// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Abilities/AbilityAsset.h"
#include "CharacterSubsystem.h"
#include "Abilities/RPGAbilitySystemComponent.h"
#include "Engine/GameInstance.h"
#include "HAL/PlatformTime.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "SaveGame/RPGSaveGame.h"
#include "Settings/CharacterSystemSettings.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

namespace CharacterAbilityLoadoutTests
{
	TRPGCoroutine<> Restore(UCharacterSubsystem* Characters, FInstancedStruct Module)
	{
		bool bFinished = false;
		const FDelegateHandle Handle = Characters->OnLoadComplete().AddLambda([&bFinished]() { bFinished = true; });
		ON_SCOPE_EXIT { Characters->OnLoadComplete().Remove(Handle); };
		Characters->LoadDataFrom(Module);
		if (!bFinished) { co_await RPGFlow::WaitDelegate(Characters, Characters->OnLoadComplete()); }
	}

	TRPGCoroutine<> RunRoundTrip(FAutomationTestBase* Test)
	{
		TStrongObjectPtr<UGameInstance> GameInstance(NewObject<UGameInstance>(GEngine));
		GameInstance->InitializeStandalone(FName(*FGuid::NewGuid().ToString()));
		UWorld* World = GameInstance->GetWorld();
		World->InitializeActorsForPlay(FURL());
		ON_SCOPE_EXIT
		{
			GameInstance->Shutdown();
			World->DestroyWorld(false);
			GEngine->DestroyWorldContext(World);
		};
		auto* Characters = GameInstance->GetSubsystem<UCharacterSubsystem>();
		TStrongObjectPtr<UCharacterAsset> Atom(LoadObject<UCharacterAsset>(nullptr, TEXT("/Game/DataAssets/Character/DA_Atom.DA_Atom")));
		TStrongObjectPtr<UCharacterAsset> Galaxy(LoadObject<UCharacterAsset>(nullptr, TEXT("/Game/DataAssets/Character/DA_Galaxy.DA_Galaxy")));
		TStrongObjectPtr<UAbilityAsset> Skill(LoadObject<UAbilityAsset>(nullptr, TEXT("/Game/DataAssets/Ability/DA_AbilityTest.DA_AbilityTest")));
		if (!Test->TestNotNull(TEXT("Character provider is present"), Characters)
			|| !Test->TestNotNull(TEXT("Atom is registered"), Atom.Get()) || !Test->TestNotNull(TEXT("Galaxy is registered"), Galaxy.Get())
			|| !Test->TestNotNull(TEXT("The shared ability definition loads"), Skill.Get())) { co_return; }

		const FRPGId AtomId = Atom->GetId();
		const FRPGId GalaxyId = Galaxy->GetId();
		const FRPGId SkillId = Skill->GetId();
		const FRPGId MissingAbilityId(FName(TEXT("a9999")));
		const FGameplayTag First = FGameplayTag::RequestGameplayTag(TEXT("Input.Ability_1"));
		const FGameplayTag Second = FGameplayTag::RequestGameplayTag(TEXT("Input.Ability_2"));
		const FGameplayTag Third = FGameplayTag::RequestGameplayTag(TEXT("Input.Ability_3"));
		const FGameplayTag NormalAttack = FGameplayTag::RequestGameplayTag(TEXT("Input.NormalAttack"));
		const auto* DefaultProperty = FindFProperty<FStructProperty>(UCharacterAsset::StaticClass(), TEXT("DefaultData"));
		FCharacterSaveData Defaults = Atom->GetDefaultData();
		Defaults.LearnedAbilities = { FAbilityData(SkillId, 3, true), FAbilityData(MissingAbilityId, 1, true) };
		Defaults.EquippedAbilities = { { First, SkillId }, { Third, MissingAbilityId }, { NormalAttack, SkillId } };
		const TGuardValue<FCharacterSaveData> AtomDefaults(*DefaultProperty->ContainerPtrToValuePtr<FCharacterSaveData>(Atom.Get()), Defaults);
		Defaults.LearnedAbilities.RemoveAt(1);
		Defaults.EquippedAbilities.Remove(Third);
		const TGuardValue<FCharacterSaveData> GalaxyDefaults(*DefaultProperty->ContainerPtrToValuePtr<FCharacterSaveData>(Galaxy.Get()), Defaults);

		auto* Settings = GetMutableDefault<UCharacterSystemSettings>();
		const TGuardValue<TArray<FRPGId>> Playable(Settings->PlayableCharacters, { AtomId, GalaxyId });
		const TGuardValue<TArray<FRPGId>> DefaultParty(Settings->DefaultPartyMembers, { AtomId });
		const TGuardValue<int32> DefaultPlayer(Settings->DefaultPlayerIndex, 0);
		auto& Learning = *FindFProperty<FSetProperty>(UAbilityAsset::StaticClass(), TEXT("AllowedCharacters"))
			->ContainerPtrToValuePtr<TSet<FRPGId>>(Skill.Get());
		auto& Allowed = *FindFProperty<FArrayProperty>(UAbilityAsset::StaticClass(), TEXT("AllowedCharacterIds"))
			->ContainerPtrToValuePtr<TArray<FRPGId>>(Skill.Get());
		const TGuardValue<TSet<FRPGId>> LearningGuard(Learning, {});
		const TGuardValue<TArray<FRPGId>> AllowedGuard(Allowed, { AtomId, GalaxyId });
		auto* CanEquip = FindFProperty<FBoolProperty>(UAbilityAsset::StaticClass(), TEXT("bCanBeEquipped"));
		const bool bOriginalCanEquip = CanEquip->GetPropertyValue_InContainer(Skill.Get());
		CanEquip->SetPropertyValue_InContainer(Skill.Get(), true);
		ON_SCOPE_EXIT { CanEquip->SetPropertyValue_InContainer(Skill.Get(), bOriginalCanEquip); };

		co_await Restore(Characters, {});
		Characters->UnlockCharacter(GalaxyId);
		Test->TestEqual(TEXT("New game seeds the authored slot"), Characters->CharacterDataMap.FindChecked(AtomId).EquippedAbilities.FindRef(First).Id, SkillId.Id);
		Test->TestFalse(TEXT("An unresolved ability is omitted from the restored slots"), Characters->CharacterDataMap.FindChecked(AtomId).EquippedAbilities.Contains(Third));
		Test->TestEqual(TEXT("The roster view lists the four player slots"), (co_await Characters->ReadCharacterAbilityLoadoutAsync(GalaxyId)).Slots.Num(), 4);
		Test->TestEqual(TEXT("Fixed attacks are outside the editing interface"), Characters->UnequipCharacterAbility(GalaxyId, NormalAttack),
			EAbilitySlotResult::InvalidSlot);
		Test->TestEqual(TEXT("An absent roster member is rejected"), Characters->UnequipCharacterAbility(FRPGId(), First),
			EAbilitySlotResult::CharacterUnavailable);

		Test->TestEqual(TEXT("A bench character can empty an authored slot"), Characters->UnequipCharacterAbility(GalaxyId, First), EAbilitySlotResult::Success);
		Allowed = { AtomId };
		Test->TestEqual(TEXT("Bench equip checks the asset's Character allowlist"),
			co_await Characters->EquipCharacterAbilityAsync(GalaxyId, Second, SkillId), EAbilitySlotResult::CharacterNotAllowed);
		Allowed = { AtomId, GalaxyId };
		Test->TestEqual(TEXT("A bench character can equip a learned skill"), co_await Characters->EquipCharacterAbilityAsync(GalaxyId, Second, SkillId),
			EAbilitySlotResult::Success);
		Test->TestFalse(TEXT("Bench slot editing preserves first-spawn attribute rules"), Characters->CharacterDataMap.FindChecked(GalaxyId).bIsSaveData);

		auto* Controller = World->SpawnActor<ARPGPlayerController>();
		Controller->SetAsLocalPlayerController();
		const auto Spawned = co_await Characters->SpawnNewPartyMembersCoreAsync({ AtomId, GalaxyId }, FVector::ZeroVector, FRotator::ZeroRotator,
			ESpawnPartyMode::ByPlayerPartyIndex);
		if (!Test->TestTrue(TEXT("The roster spawns through the normal party path"), Spawned.IsSuccess()))
		{
			Test->AddInfo(Spawned.ErrorMessage);
			co_return;
		}
		ABaseCharacter* OldAtom = Characters->GetPartyMemberInstanceById(AtomId);
		ABaseCharacter* LiveGalaxy = Characters->GetPartyMemberInstanceById(GalaxyId);
		if (!Test->TestNotNull(TEXT("Atom is a committed instance"), OldAtom) || !Test->TestNotNull(TEXT("Galaxy joins the party"), LiveGalaxy)) { co_return; }
		const FGuid OldAtomGuid = OldAtom->GetInstanceId();
		const auto& GalaxySlots = LiveGalaxy->AbilitySystemComponent->GetEquippedAbilities();
		Test->TestFalse(TEXT("The deliberately cleared slot stays empty when the bench member joins"), GalaxySlots.Contains(First));
		Test->TestEqual(TEXT("The other bench edit makes it to the live ASC"), GalaxySlots.FindRef(Second).Id, SkillId.Id);
		Controller->PossessCharacter(LiveGalaxy);
		Test->TestTrue(TEXT("The controller switches to the other character"), Controller->GetPawn() == LiveGalaxy);
		Test->TestEqual(TEXT("Switching the controlled Pawn preserves Atom's slot"), OldAtom->AbilitySystemComponent->GetEquippedAbilities().FindRef(First).Id,
			SkillId.Id);
		Controller->PossessCharacter(OldAtom);

		Test->TestEqual(TEXT("A live character can equip a second copy of the input binding"),
			co_await Characters->EquipCharacterAbilityAsync(AtomId, Second, SkillId), EAbilitySlotResult::Success);
		Test->TestEqual(TEXT("Unload only the first slot"), Characters->UnequipCharacterAbility(AtomId, First), EAbilitySlotResult::Success);
		FInstancedStruct CharacterModule;
		Characters->SaveDataTo(CharacterModule);
		TStrongObjectPtr<URPGSaveGame> Save(NewObject<URPGSaveGame>());
		Save->SaveModules.Add(Characters->GetSaveModuleType(), CharacterModule);
		const FString SlotName = TEXT("IronicRPG-AbilityLoadout-") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		ON_SCOPE_EXIT { UGameplayStatics::DeleteGameInSlot(SlotName, 0); };
		if (!Test->TestTrue(TEXT("The current provider payload writes to a real save file"), UGameplayStatics::SaveGameToSlot(Save.Get(), SlotName, 0))) { co_return; }
		TStrongObjectPtr<URPGSaveGame> Loaded(Cast<URPGSaveGame>(UGameplayStatics::LoadGameFromSlot(SlotName, 0)));
		if (!Test->TestNotNull(TEXT("The real save file can be read"), Loaded.Get())) { co_return; }

		co_await Characters->EquipCharacterAbilityAsync(AtomId, First, SkillId);
		co_await Restore(Characters, Loaded->SaveModules.FindChecked(Characters->GetSaveModuleType()));
		Characters->SaveCharacterDataToMap(OldAtom);
		Test->TestFalse(TEXT("An old Pawn cannot overwrite the loaded empty slot"), Characters->CharacterDataMap.FindChecked(AtomId).EquippedAbilities.Contains(First));
		const auto Rebuilt = co_await Characters->SpawnPartyMembersCoreAsync(FVector::ZeroVector, FRotator::ZeroRotator, ESpawnPartyMode::ByPlayerPartyIndex);
		if (!Test->TestTrue(TEXT("Loaded party reconstructs the ASC"), Rebuilt.IsSuccess())) { co_return; }
		ABaseCharacter* NewAtom = Characters->GetPartyMemberInstanceById(AtomId);
		if (!Test->TestNotNull(TEXT("Loaded Atom is present"), NewAtom)) { co_return; }
		Test->TestNotEqual(TEXT("A load of the same roster replaces old Pawns"), NewAtom->GetInstanceId(), OldAtomGuid);
		Test->TestFalse(TEXT("An emptied slot stays empty after disk load"), NewAtom->AbilitySystemComponent->GetEquippedAbilities().Contains(First));
		Test->TestEqual(TEXT("A surviving slot is rehydrated on the new Spec"),
			NewAtom->AbilitySystemComponent->GetEquippedAbilities().FindRef(Second).Id, SkillId.Id);
		Test->TestEqual(TEXT("The fixed default binding survives load"),
			NewAtom->AbilitySystemComponent->GetEquippedAbilities().FindRef(NormalAttack).Id, SkillId.Id);

		Characters->PartyTravelStart();
		Characters->DespawnPartyMembers();
		const auto Travel = co_await Characters->SpawnPartyMembersCoreAsync(FVector(100.f, 0.f, 0.f), FRotator::ZeroRotator, ESpawnPartyMode::ByPlayerPartyIndex);
		if (!Test->TestTrue(TEXT("Travel reconstructs the party from its snapshots"), Travel.IsSuccess())) { co_return; }
		Characters->PartyTravelEnd();
		NewAtom = Characters->GetPartyMemberInstanceById(AtomId);
		if (!Test->TestNotNull(TEXT("Travel brings back Atom"), NewAtom)) { co_return; }
		Test->TestEqual(TEXT("Travel preserves the edited slot"), NewAtom->AbilitySystemComponent->GetEquippedAbilities().FindRef(Second).Id, SkillId.Id);
		NewAtom->AbilitySystemComponent->UnlearnAbility(SkillId);
		Characters->SaveDataTo(CharacterModule);
		Test->TestTrue(TEXT("Forgetting clears all saved bindings to the skill"),
			CharacterModule.Get<FCharacterSaveModule>().CharacterData.FindChecked(AtomId).EquippedAbilities.IsEmpty());

		const auto Leave = co_await Characters->BeginCharacterTemporaryLeaveAsync(GalaxyId);
		Test->TestTrue(TEXT("The recruited character can temporarily leave"), Leave.IsSuccess());
		const auto Away = co_await Characters->ReadCharacterAbilityLoadoutAsync(GalaxyId);
		Test->TestEqual(TEXT("An away character can still read her saved skills"), Away.Result, EAbilitySlotResult::Success);
		Test->TestFalse(TEXT("Temporarily away characters are read-only"), Away.bCanEdit);
		Test->TestEqual(TEXT("An away character cannot unequip"), Characters->UnequipCharacterAbility(GalaxyId, Second),
			EAbilitySlotResult::CharacterUnavailable);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharacterAbilityLoadoutRoundTripTest, "IronicRPG.CharacterSystem.AbilityLoadout.RoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharacterAbilityLoadoutRoundTripTest::RunTest(const FString&)
{
	auto Task = CharacterAbilityLoadoutTests::RunRoundTrip(this);
	const double Deadline = FPlatformTime::Seconds() + 30.0;
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Task = MoveTemp(Task), Deadline]() mutable
	{
		if (Task.IsDone()) { return true; }
		if (FPlatformTime::Seconds() < Deadline) { return false; }
		AddError(TEXT("Timed out waiting for the character ability loadout round trip."));
		Task.Cancel();
		return true;
	}));
	return true;
}
#endif
