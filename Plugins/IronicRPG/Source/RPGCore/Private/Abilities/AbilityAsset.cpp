// Copyright Ironic Studio. All Rights Reserved.


#include "Abilities/AbilityAsset.h"

#include "Abilities/RPGGameplayAbility.h"

#if WITH_EDITOR
#include "AssetRegistry/AssetData.h"
#include "Characters/CharacterAsset.h"
#include "Engine/AssetManager.h"
#include "Misc/DataValidation.h"
#endif

UAbilityAsset::UAbilityAsset(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
#if WITH_EDITOR
	FCoreUObjectDelegates::OnObjectTransacted.AddUObject(this, &UAbilityAsset::OnObjectTransacted);
#endif // WITH_EDITOR
}

UAbilityAsset::~UAbilityAsset()
{
#if WITH_EDITOR
	FCoreUObjectDelegates::OnObjectTransacted.RemoveAll(this);
#endif // WITH_EDITOR
}

EAbilityEquipEligibility UAbilityAsset::EvaluateEquipEligibility(FRPGId CharacterId) const
{
	if (!bCanBeEquipped) { return EAbilityEquipEligibility::NotEquippable; }
	if (AllowedCharacterIds.IsEmpty() || (CharacterId.IsValid() && AllowedCharacterIds.Contains(CharacterId)))
	{
		return EAbilityEquipEligibility::Allowed;
	}
	return EAbilityEquipEligibility::CharacterNotAllowed;
}

EAbilitySlotResult UAbilityAsset::GetEquipSlotResult(FRPGId CharacterId) const
{
	const EAbilityEquipEligibility Eligibility = EvaluateEquipEligibility(CharacterId);
	if (Eligibility == EAbilityEquipEligibility::Allowed) { return EAbilitySlotResult::Success; }
	return Eligibility == EAbilityEquipEligibility::NotEquippable ? EAbilitySlotResult::NotEquippable : EAbilitySlotResult::CharacterNotAllowed;
}

#if WITH_EDITOR
EDataValidationResult UAbilityAsset::IsDataValid(FDataValidationContext& Context) const
{
	EDataValidationResult Result = CombineDataValidationResults(Super::IsDataValid(Context), EDataValidationResult::Valid);

	const FName CharacterType = UCharacterAsset::GetAssetTypeStatic();
	TSet<FName> SeenIds;
	for (int32 Index = 0; Index < AllowedCharacterIds.Num(); ++Index)
	{
		const FRPGId& CharacterId = AllowedCharacterIds[Index];
		FText Error;
		if (!CharacterId.IsValid())
		{
			Error = NSLOCTEXT("AbilityAsset", "EmptyAllowedCharacter", "Select a Character RPG ID.");
		}
		else if (SeenIds.Contains(CharacterId.Id))
		{
			Error = FText::Format(NSLOCTEXT("AbilityAsset", "DuplicateAllowedCharacter", "Character RPG ID {0} is listed more than once."),
				FText::FromName(CharacterId.Id));
		}
		else
		{
			SeenIds.Add(CharacterId.Id);
			const FPrimaryAssetId AssetId(CharacterType, CharacterId.Id);
			FAssetData AssetData;
			if (CharacterId.GetIdType() != CharacterType || !UAssetManager::Get().GetPrimaryAssetData(AssetId, AssetData)
				|| AssetData.GetPrimaryAssetId() != AssetId || !AssetData.IsInstanceOf<UCharacterAsset>(EResolveClass::Yes))
			{
				Error = FText::Format(NSLOCTEXT("AbilityAsset", "UnknownAllowedCharacter", "RPG ID {0} does not identify a registered Character asset."),
					FText::FromName(CharacterId.Id));
			}
		}
		if (!Error.IsEmpty())
		{
			Context.AddError(FText::Format(NSLOCTEXT("AbilityAsset", "AllowedCharacterEntryError", "Allowed Characters[{0}]: {1}"),
				FText::AsNumber(Index), Error));
			Result = EDataValidationResult::Invalid;
		}
	}
	return Result;
}

void UAbilityAsset::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	
	const FName PropertyName = PropertyChangedEvent.MemberProperty->GetFName();

	if (PropertyName == GET_MEMBER_NAME_CHECKED(UAbilityAsset, AbilityClass))
	{
		if (URPGGameplayAbility* AbilityCDO = AbilityClass->GetDefaultObject<URPGGameplayAbility>())
		{
			// Update the RequireAnimTagContainers array size based on the AbilityCDO's RequiredAnimMontageCount
			RequireAnimTagContainers.SetNum(AbilityCDO->GetRequiredMontageCount());
		}
		else
		{
			RequireAnimTagContainers.Empty();
		}
	}
	else if (PropertyName == GET_MEMBER_NAME_CHECKED(UAbilityAsset, DefaultCostSpec))
	{
		for (FAbilityCostEntry& CostEntry : DefaultCostSpec.CostEntries)
		{
			switch (CostEntry.CalcType)
			{
			case EMagnitudeCalcType::Flat:
				CostEntry.Magnitude.Value = FMath::Max(0.f, CostEntry.Magnitude.Value);
				break;
			case EMagnitudeCalcType::PercentOfMax:
			case EMagnitudeCalcType::PercentOfCurrent:
				CostEntry.Magnitude.Value = FMath::Clamp(CostEntry.Magnitude.Value, 0.f, 1.f);
				break;
			}
		}
	}
}

void UAbilityAsset::OnObjectTransacted(UObject* Object, const FTransactionObjectEvent& Event)
{
	if (!Event.GetChangedProperties().Contains(GET_MEMBER_NAME_CHECKED(URPGGameplayAbility, RequiredMontageCount)))
	{
		return;
	}

	if (!AbilityClass)
	{
		return;
	}

	if (!AbilityClass.IsValid())
	{
		AbilityClass.LoadSynchronous();
	}

	// Check if the AbilityClass's CDO is the same as the Ability passed in
	if (URPGGameplayAbility* AbilityCDO = AbilityClass->GetDefaultObject<URPGGameplayAbility>())
	{
		if (Object == AbilityCDO)
		{
			// Update the RequireAnimTagContainers array size based on the AbilityCDO's RequiredAnimMontageCount
			RequireAnimTagContainers.SetNum(AbilityCDO->GetRequiredMontageCount());

			MarkPackageDirty();
		}
	}
}
#endif // WITH_EDITOR
