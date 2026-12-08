// Copyright Ironic Studio. All Rights Reserved.

#include "CharacterSubsystem.h"
#include "Abilities/RPGAbilitySystemComponent.h"
#include "Characters/Attributes/LevelAttributeSet.h"
#include "GameplayEffectAggregator.h"
#include "Rewards/GameplayRewards.h"

bool UCharacterSubsystem::GrantExperienceRewards(TConstArrayView<FCharacterExperienceReward> Rewards, FString& Diagnostic)
{
	if (bIsSpawningPartyMembers)
	{
		Diagnostic = TEXT("Character experience cannot be granted while replacing the party.");
		return false;
	}

	TMap<FRPGId, int64> Totals;
	for (const FCharacterExperienceReward& Reward : Rewards)
	{
		if (!Reward.CharacterId.IsValid() || Reward.CharacterId.GetRebuiltIdType() != UCharacterAsset::GetAssetTypeStatic() || Reward.Experience <= 0)
		{
			Diagnostic = TEXT("Experience rewards require a Character RPGId and a positive amount.");
			return false;
		}
		Totals.FindOrAdd(Reward.CharacterId) += Reward.Experience;
	}

	struct FExperienceChange
	{
		FRPGId CharacterId;
		TWeakObjectPtr<URPGAbilitySystemComponent> ASC;
		float NewBase;
	};

	const FGameplayAttribute Attribute = ULevelAttributeSet::GetCurrentExpAttribute();
	const float DefaultExperience = GetDefault<ULevelAttributeSet>()->GetCurrentExp();
	TArray<FExperienceChange> Changes;
	for (const auto& Pair : Totals)
	{
		const FCharacterSaveData* Stored = CharacterDataMap.Find(Pair.Key);
		if (!Stored)
		{
			Diagnostic = FString::Printf(TEXT("No saved character data for %s."), *Pair.Key.ToString());
			return false;
		}

		ABaseCharacter* Member = GetPartyMemberInstanceById(Pair.Key);
		URPGAbilitySystemComponent* ASC = Member ? Member->AbilitySystemComponent.Get() : nullptr;
		if (Member && (!Member->IsCharacterDataInitialized() || !ASC || !ASC->HasAttributeSetForAttribute(Attribute)))
		{
			Diagnostic = FString::Printf(TEXT("Character %s has no ready experience attribute."), *Pair.Key.ToString());
			return false;
		}
		const float* StoredBase = Stored->Attributes.Find(Attribute);
		const float OldBase = ASC ? ASC->GetNumericAttributeBase(Attribute) : (StoredBase ? *StoredBase : DefaultExperience);
		const float NewBase = static_cast<float>(static_cast<double>(OldBase) + Pair.Value);
		if (!FMath::IsFinite(NewBase) || NewBase <= OldBase)
		{
			Diagnostic = FString::Printf(TEXT("Character %s cannot store the experience increase."), *Pair.Key.ToString());
			return false;
		}
		Changes.Add({Pair.Key, ASC, NewBase});
	}

	for (const FExperienceChange& Change : Changes)
	{
		CharacterDataMap.FindChecked(Change.CharacterId).Attributes.Add(Attribute, Change.NewBase);
	}
	FScopedAggregatorOnDirtyBatch Batch;
	for (const FExperienceChange& Change : Changes)
	{
		if (URPGAbilitySystemComponent* ASC = Change.ASC.Get()) { ASC->SetNumericAttributeBase(Attribute, Change.NewBase); }
	}
	return true;
}
