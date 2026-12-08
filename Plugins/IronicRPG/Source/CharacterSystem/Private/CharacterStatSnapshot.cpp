// Copyright Ironic Studio. All Rights Reserved.

#include "CharacterStatSnapshot.h"

#include "CharacterSubsystem.h"
#include "Characters/Attributes/CombatAttributeSet.h"
#include "Characters/Attributes/LevelAttributeSet.h"
#include "Abilities/RPGAbilitySystemComponent.h"
#include "Characters/Components/CombatComponent.h"

TArray<FRPGId> UCharacterSubsystem::GetUnlockedCharacterIds() const
{
	TArray<FRPGId> Result;
	for (const auto& Entry : CharacterRoster)
	{
		if (Entry.Key.IsValid() && Entry.Value.bUnlocked) { Result.Add(Entry.Key); }
	}
	return Result;
}

FCharacterStatSnapshot UCharacterSubsystem::ReadCharacterStats(FRPGId Id) const
{
	FCharacterStatSnapshot Result;
	if (!Id.IsValid() || !GetCharacterRosterState(Id).bUnlocked) { return Result; }

	ABaseCharacter* Member = GetPartyMemberInstanceById(Id);
	const URPGAbilitySystemComponent* ASC = IsValid(Member) && Member->IsCharacterDataInitialized() ? Member->AbilitySystemComponent.Get() : nullptr;
	const FCharacterSaveData* Saved = CharacterDataMap.Find(Id);
	auto Read = [ASC, Saved](const FGameplayAttribute& Attribute) -> TOptional<float>
	{
		if (ASC)
		{
			if (ASC->HasAttributeSetForAttribute(Attribute)) { return ASC->GetNumericAttribute(Attribute); }
		}
		else if (const float* Value = Saved ? Saved->Attributes.Find(Attribute) : nullptr)
		{
			return *Value;
		}
		return {};
	};

	Result.bLive = ASC != nullptr;
	if (ASC)
	{
		for (UAttributeSet* Set : ASC->GetSpawnedAttributes())
		{
			if (ULevelAttributeSet* Level = Cast<ULevelAttributeSet>(Set)) { Result.LiveLevelSet = Level; }
			if (UCombatAttributeSet* Combat = Cast<UCombatAttributeSet>(Set)) { Result.LiveCombatSet = Combat; }
		}
		Result.LiveCombat = Member->FindComponentByClass<UCombatComponent>();
	}

	Result.Level = Read(ULevelAttributeSet::GetLevelAttribute());
	Result.Experience = Read(ULevelAttributeSet::GetCurrentExpAttribute());
	Result.ExperienceThreshold = Read(ULevelAttributeSet::GetExpToNextLevelAttribute());
	Result.Health = Read(UCombatAttributeSet::GetHealthAttribute());
	Result.MaxHealth = Read(UCombatAttributeSet::GetMaxHealthAttribute());
	Result.SpiritEnergy = Read(UCombatAttributeSet::GetSpiritEnergyAttribute());
	Result.MaxSpiritEnergy = Read(UCombatAttributeSet::GetMaxSpiritEnergyAttribute());
	Result.Attack = Read(UCombatAttributeSet::GetAttackAttribute());
	Result.Defense = Read(UCombatAttributeSet::GetDefenseAttribute());
	return Result;
}
