// Copyright Ironic Studio. All Rights Reserved.

#include "CharacterAbilityLoadout.h"

#include "CharacterSubsystem.h"

#include "Abilities/AbilityAsset.h"
#include "Assets/RPGAssetLibrary.h"
#include "Abilities/RPGAbilitySystemComponent.h"

namespace
{
	const TArray<FGameplayTag>& GetPlayerAbilitySlots()
	{
		static const TArray<FGameplayTag> Slots = {
			FGameplayTag::RequestGameplayTag(TEXT("Input.Ability_1")),
			FGameplayTag::RequestGameplayTag(TEXT("Input.Ability_2")),
			FGameplayTag::RequestGameplayTag(TEXT("Input.Ability_3")),
			FGameplayTag::RequestGameplayTag(TEXT("Input.Ability_4"))
		};
		return Slots;
	}

	template<typename T>
	void AddRegisteredDefinition(TSet<FRPGId>& Ids, FRPGId Id)
	{
		if (Id.IsValid() && Id.GetIdType() == T::GetAssetTypeStatic() && !UAssetManager::Get().GetPrimaryAssetPath(Id.ToPrimaryAssetId()).IsNull())
		{
			Ids.Add(Id);
		}
	}

	template<typename T>
	const T* FindExactDefinition(FRPGId Id)
	{
		const T* Asset = Id.IsValid() ? URPGAssetLibrary::GetRPGAsset<T>(Id) : nullptr;
		return IsValid(Asset) && Asset->GetId() == Id ? Asset : nullptr;
	}

	EAbilitySlotResult GetStoredAbilityEligibility(FRPGId CharacterId, FRPGId AbilityId, const TMap<FRPGId, FAbilityData>& KnownAbilities)
	{
		if (!KnownAbilities.Contains(AbilityId)) { return EAbilitySlotResult::AbilityNotLearned; }
		const UAbilityAsset* Asset = FindExactDefinition<UAbilityAsset>(AbilityId);
		if (!Asset || Asset->GetAbilityClass().IsNull()) { return EAbilitySlotResult::MissingAbilityAsset; }
		if (!Asset->AllowsLearningForCharacter(CharacterId)) { return EAbilitySlotResult::AbilityNotLearned; }
		return Asset->GetEquipSlotResult(CharacterId);
	}
}

bool UCharacterSubsystem::IsCurrentManagedCharacter(const ABaseCharacter* Character) const
{
	if (!Character || !Character->UsesCharacterDataMap()) { return false; }
	const uint32* LoadSerial = ManagedCharacterLoads.Find(TWeakObjectPtr<const ABaseCharacter>(Character));
	return LoadSerial && *LoadSerial == LoadRequestSerial;
}

bool UCharacterSubsystem::IsCommittedPartyInstance(const ABaseCharacter* Character) const
{
	const int32 Index = PartyMemberIds.IndexOfByKey(Character->GetId());
	return PartyMemberGuids.IsValidIndex(Index) && PartyMemberGuids[Index] == Character->GetInstanceId()
		&& InstanceCharacters.FindRef(PartyMemberGuids[Index]).Get() == Character;
}

URPGAbilitySystemComponent* UCharacterSubsystem::FindPartyAbilitySystem(FRPGId CharacterId) const
{
	ABaseCharacter* Character = GetPartyMemberInstanceById(CharacterId);
	if (!Character || Character->GetId() != CharacterId || !IsCurrentManagedCharacter(Character)) { return nullptr; }

	URPGAbilitySystemComponent* ASC = Character->AbilitySystemComponent;
	return IsValid(ASC) && ASC->GetAvatarActor() == Character ? ASC : nullptr;
}

EAbilitySlotResult UCharacterSubsystem::CheckAbilityLoadoutAccess(FRPGId CharacterId, bool bEditing) const
{
	if (bRestoringCharacterData || (bEditing && bIsSpawningPartyMembers)) { return EAbilitySlotResult::StateChanged; }

	const FCharacterRosterState RosterState = GetCharacterRosterState(CharacterId);
	if (!RosterState.bUnlocked || (bEditing && RosterState.bTemporarilyAway)) { return EAbilitySlotResult::CharacterUnavailable; }
	if (!CharacterDataMap.Contains(CharacterId)) { return EAbilitySlotResult::MissingCharacterData; }
	if (bEditing && (!GetWorld() || GetWorld()->GetNetMode() == NM_Client)) { return EAbilitySlotResult::NotAuthority; }
	return EAbilitySlotResult::Success;
}

TMap<FRPGId, FAbilityData> UCharacterSubsystem::ReadStoredAbilities(const FCharacterSaveData& Data, const UCharacterAsset* Definition) const
{
	TMap<FRPGId, FAbilityData> Result;
	for (FAbilityData Record : Data.LearnedAbilities)
	{
		if (!Record.AbilityId.IsValid()) { continue; }
		Record.bSaveToCharacterData = true;
		Result.Add(Record.AbilityId, Record);
	}

	const ABaseCharacter* Defaults = PlayableCharacterClass ? PlayableCharacterClass.GetDefaultObject() : GetDefault<ABaseCharacter>();
	for (const FAbilityData& Innate : Defaults->GetInnateAbilitiesForAsset(Definition))
	{
		if (Innate.AbilityId.IsValid()) { Result.Add(Innate.AbilityId, Innate); }
	}
	return Result;
}

FRPGVoidCoroutine UCharacterSubsystem::ReadCharacterAbilityLoadout(FRPGId CharacterId, FCharacterAbilityLoadout& Loadout, FLatentActionInfo LatentInfo)
{
	Loadout = co_await ReadCharacterAbilityLoadoutAsync(CharacterId);
}

TRPGCoroutine<FCharacterAbilityLoadout> UCharacterSubsystem::ReadCharacterAbilityLoadoutAsync(FRPGId CharacterId)
{
	FCharacterAbilityLoadout Loadout;
	Loadout.Result = CheckAbilityLoadoutAccess(CharacterId, false);
	if (Loadout.Result != EAbilitySlotResult::Success) { co_return Loadout; }

	const TWeakObjectPtr<UCharacterSubsystem> WeakThis(this);
	const TWeakObjectPtr<UWorld> RequestWorld(GetWorld());
	const uint32 LoadSerial = LoadRequestSerial;

	if (!FindPartyAbilitySystem(CharacterId))
	{
		TSet<FRPGId> DefinitionIds;
		AddRegisteredDefinition<UCharacterAsset>(DefinitionIds, CharacterId);
		if (!DefinitionIds.IsEmpty()) { co_await URPGAssetLibrary::LoadAssetByRPGIdAsync<UCharacterAsset>(CharacterId, {}); }
		if (!WeakThis.IsValid() || LoadRequestSerial != LoadSerial || RequestWorld.Get() != GetWorld())
		{
			Loadout.Result = EAbilitySlotResult::StateChanged;
			co_return Loadout;
		}

		Loadout.Result = CheckAbilityLoadoutAccess(CharacterId, false);
		if (Loadout.Result != EAbilitySlotResult::Success) { co_return Loadout; }

		TSet<FRPGId> AbilityIds;
		const auto Abilities = ReadStoredAbilities(CharacterDataMap.FindChecked(CharacterId), FindExactDefinition<UCharacterAsset>(CharacterId));
		for (const auto& Pair : Abilities) { AddRegisteredDefinition<UAbilityAsset>(AbilityIds, Pair.Key); }
		if (!AbilityIds.IsEmpty()) { co_await URPGAssetLibrary::LoadAssetArrayByRPGIdsAsync<UAbilityAsset>(AbilityIds.Array(), {}); }
		if (!WeakThis.IsValid() || LoadRequestSerial != LoadSerial || RequestWorld.Get() != GetWorld())
		{
			Loadout.Result = EAbilitySlotResult::StateChanged;
			co_return Loadout;
		}
	}

	Loadout.Result = CheckAbilityLoadoutAccess(CharacterId, false);
	if (Loadout.Result != EAbilitySlotResult::Success) { co_return Loadout; }

	const URPGAbilitySystemComponent* ASC = FindPartyAbilitySystem(CharacterId);
	const UCharacterAsset* Definition = ASC ? nullptr : FindExactDefinition<UCharacterAsset>(CharacterId);
	const FCharacterSaveData& Stored = CharacterDataMap.FindChecked(CharacterId);
	const auto& Equipped = ASC ? ASC->GetEquippedAbilities() : Stored.EquippedAbilities;
	const auto Abilities = ASC ? ASC->GetLearnedAbilities() : ReadStoredAbilities(Stored, Definition);
	Loadout.bCanEdit = (ASC || Definition) && CheckAbilityLoadoutAccess(CharacterId, true) == EAbilitySlotResult::Success;

	for (FGameplayTag Slot : GetPlayerAbilitySlots())
	{
		FCharacterAbilitySlot& Entry = Loadout.Slots.AddDefaulted_GetRef();
		Entry.Slot = Slot;
		Entry.AbilityId = Equipped.FindRef(Slot);
	}

	for (const auto& Pair : Abilities)
	{
		FAbilityData Data = Pair.Value;
		if (ASC && !ASC->FindAbilityDataById(Pair.Key, Data)) { continue; }

		FCharacterAbilityChoice& Choice = Loadout.Abilities.AddDefaulted_GetRef();
		Choice.AbilityId = Pair.Key;
		Choice.Level = Data.Level;
		Choice.bInnate = !Data.bSaveToCharacterData;
		Choice.Eligibility = ASC ? ASC->GetAbilitySlotEligibility(Pair.Key) : GetStoredAbilityEligibility(CharacterId, Pair.Key, Abilities);
	}
	Loadout.Abilities.Sort([](const FCharacterAbilityChoice& A, const FCharacterAbilityChoice& B) { return A.AbilityId.Id.LexicalLess(B.AbilityId.Id); });
	co_return Loadout;
}

FRPGVoidCoroutine UCharacterSubsystem::EquipCharacterAbility(FRPGId CharacterId, FGameplayTag Slot, FRPGId AbilityId,
	EAbilitySlotResult& Result, FLatentActionInfo LatentInfo)
{
	Result = co_await EquipCharacterAbilityAsync(CharacterId, Slot, AbilityId);
}

TRPGCoroutine<EAbilitySlotResult> UCharacterSubsystem::EquipCharacterAbilityAsync(FRPGId CharacterId, FGameplayTag Slot, FRPGId AbilityId,
	TFunction<bool()> CanCommit)
{
	if (!GetPlayerAbilitySlots().Contains(Slot)) { co_return EAbilitySlotResult::InvalidSlot; }
	EAbilitySlotResult Result = CheckAbilityLoadoutAccess(CharacterId, true);
	if (Result != EAbilitySlotResult::Success) { co_return Result; }

	const uint32 LoadSerial = LoadRequestSerial;
	if (!FindPartyAbilitySystem(CharacterId))
	{
		const TWeakObjectPtr<UCharacterSubsystem> WeakThis(this);
		const TWeakObjectPtr<UWorld> RequestWorld(GetWorld());
		const FRPGId PreviousId = CharacterDataMap.FindChecked(CharacterId).EquippedAbilities.FindRef(Slot);
		TSet<FRPGId> DefinitionIds;
		AddRegisteredDefinition<UCharacterAsset>(DefinitionIds, CharacterId);
		AddRegisteredDefinition<UAbilityAsset>(DefinitionIds, AbilityId);
		if (!DefinitionIds.IsEmpty()) { co_await URPGAssetLibrary::LoadAssetArrayByRPGIdsAsync<URPGPrimaryAsset>(DefinitionIds.Array(), {}); }
		if (!WeakThis.IsValid() || LoadRequestSerial != LoadSerial || RequestWorld.Get() != GetWorld()) { co_return EAbilitySlotResult::StateChanged; }

		Result = CheckAbilityLoadoutAccess(CharacterId, true);
		if (Result != EAbilitySlotResult::Success) { co_return Result; }
		const auto* ASC = FindPartyAbilitySystem(CharacterId);
		const auto& Slots = ASC ? ASC->GetEquippedAbilities() : CharacterDataMap.FindChecked(CharacterId).EquippedAbilities;
		const FRPGId CurrentId = Slots.FindRef(Slot);
		if (CurrentId != PreviousId && CurrentId != AbilityId) { co_return EAbilitySlotResult::StateChanged; }
	}

	if (CanCommit && !CanCommit()) { co_return EAbilitySlotResult::StateChanged; }
	if (URPGAbilitySystemComponent* ASC = FindPartyAbilitySystem(CharacterId))
	{
		Result = ASC->TryEquipAbilityById(AbilityId, Slot);
		if (LoadSerial != LoadRequestSerial) { co_return EAbilitySlotResult::StateChanged; }
		if (Result == EAbilitySlotResult::Success) { SaveCharacterDataToMap(ASC->GetBaseCharacterOwner()); }
		co_return Result;
	}

	const UCharacterAsset* Definition = FindExactDefinition<UCharacterAsset>(CharacterId);
	if (!Definition) { co_return EAbilitySlotResult::MissingCharacterData; }
	FCharacterSaveData& Stored = CharacterDataMap.FindChecked(CharacterId);
	const auto Abilities = ReadStoredAbilities(Stored, Definition);
	Result = GetStoredAbilityEligibility(CharacterId, AbilityId, Abilities);
	if (Result == EAbilitySlotResult::Success) { Stored.EquippedAbilities.Add(Slot, AbilityId); }
	co_return Result;
}

EAbilitySlotResult UCharacterSubsystem::UnequipCharacterAbility(FRPGId CharacterId, FGameplayTag Slot)
{
	if (!GetPlayerAbilitySlots().Contains(Slot)) { return EAbilitySlotResult::InvalidSlot; }
	EAbilitySlotResult Result = CheckAbilityLoadoutAccess(CharacterId, true);
	if (Result != EAbilitySlotResult::Success) { return Result; }

	if (URPGAbilitySystemComponent* ASC = FindPartyAbilitySystem(CharacterId))
	{
		const uint32 LoadSerial = LoadRequestSerial;
		Result = ASC->TryUnequipAbilityByInputId(Slot);
		if (LoadSerial != LoadRequestSerial) { return EAbilitySlotResult::StateChanged; }
		if (Result == EAbilitySlotResult::Success) { SaveCharacterDataToMap(ASC->GetBaseCharacterOwner()); }
		return Result;
	}

	CharacterDataMap.FindChecked(CharacterId).EquippedAbilities.Remove(Slot);
	return EAbilitySlotResult::Success;
}

void UCharacterSubsystem::RestoreSavedAbilitySlots(uint32 LoadSerial)
{
	TSet<FRPGId> DefinitionIds;
	for (const auto& Pair : CharacterDataMap)
	{
		if (Pair.Value.EquippedAbilities.IsEmpty()) { continue; }
		AddRegisteredDefinition<UCharacterAsset>(DefinitionIds, Pair.Key);
		for (const auto& Slot : Pair.Value.EquippedAbilities) { AddRegisteredDefinition<UAbilityAsset>(DefinitionIds, Slot.Value); }
	}

	URPGAssetLibrary::LoadAssetArrayByRPGIdsAsync(DefinitionIds.Array(), {},
		[WeakThis = TWeakObjectPtr<UCharacterSubsystem>(this), LoadSerial](TArray<URPGPrimaryAsset*>)
		{
			UCharacterSubsystem* Self = WeakThis.Get();
			if (!Self || LoadSerial != Self->LoadRequestSerial || !Self->bRestoringCharacterData) { return; }

			for (auto& Pair : Self->CharacterDataMap)
			{
				if (Pair.Value.EquippedAbilities.IsEmpty()) { continue; }
				const UCharacterAsset* Definition = FindExactDefinition<UCharacterAsset>(Pair.Key);
				const auto Abilities = Self->ReadStoredAbilities(Pair.Value, Definition);
				for (auto It = Pair.Value.EquippedAbilities.CreateIterator(); It; ++It)
				{
					const EAbilitySlotResult Result = It.Key().IsValid()
						? GetStoredAbilityEligibility(Pair.Key, It.Value(), Abilities) : EAbilitySlotResult::InvalidSlot;
					if (Result != EAbilitySlotResult::Success)
					{
						UE_LOG(LogCharacterSubsystem, Warning, TEXT("Skipped saved ability slot %s for %s (%s): %s"),
							*It.Key().ToString(), *Pair.Key.ToString(), *It.Value().ToString(), *UEnum::GetValueAsString(Result));
						It.RemoveCurrent();
					}
				}
			}
			Self->CompleteCharacterDataLoad(LoadSerial);
		});
}

void UCharacterSubsystem::CompleteCharacterDataLoad(uint32 LoadSerial)
{
	if (LoadSerial != LoadRequestSerial) { return; }
	bRestoringCharacterData = false;
	OnCharacterDataRestored.Broadcast();
	if (LoadSerial != LoadRequestSerial) { return; }
	OnCharacterRosterChanged.Broadcast();
	if (LoadSerial == LoadRequestSerial) { OnLoadComplete().Broadcast(); }
}
