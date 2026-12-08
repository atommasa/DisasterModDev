// Copyright Ironic Studio. All Rights Reserved.


#include "Characters/CharacterAsset.h"
#include "Settings/EquipmentSettings.h"
#include "Characters/CharacterAppearanceAsset.h"
#include "Engine/AssetManager.h"
#include "UObject/ObjectSaveContext.h"
#include "Characters/Attributes/LevelAttributeSet.h"
#if WITH_EDITOR
#include "Assets/RPGAssetLibrary.h"
#include "Items/ItemAsset.h"
#include "Misc/DataValidation.h"
#include "StateTree.h"
#endif

void UCharacterAsset::PostLoad()
{
	Super::PostLoad();
	NormalizeAbilityDefinitions();
	MigrateDefaultModelSource();
	if (!StateTree.IsNull())
	{
		if (StateTreeConfig.Root.StateTree.IsNull()) { StateTreeConfig.Root.StateTree = StateTree; }
		StateTree.Reset();
	}
}

namespace
{
void SetAbilitySavePolicy(TArray<FAbilityData>& Abilities, bool bSave)
{
	for (FAbilityData& Ability : Abilities)
	{
		Ability.bSaveToCharacterData = bSave;
#if WITH_EDITORONLY_DATA
		Ability.bSavePolicyLock = true;
#endif
	}
}
}

void UCharacterAsset::NormalizeAbilityDefinitions()
{
	SetAbilitySavePolicy(DefaultData.LearnedAbilities, true);
	SetAbilitySavePolicy(InnateAbilities, false);
}

void UCharacterAsset::PreSave(FObjectPreSaveContext SaveContext)
{
	NormalizeAbilityDefinitions();
#if WITH_EDITOR
	// Saving is an editor authoring path; runtime migration never loads synchronously.
	if (!DefaultAppearanceId.IsValid() && !DefaultAppearance.IsNull()) { DefaultAppearance.LoadSynchronous(); }
#endif
	MigrateDefaultModelSource();
	Super::PreSave(SaveContext);
}

ECharacterModelMode UCharacterAsset::GetModelMode() const
{
	if (!bModelSourceInitialized && (!DefaultAppearance.IsNull() || DefaultAppearanceId.IsValid())) { return ECharacterModelMode::Appearance; }
	return ModelMode;
}

FRPGId UCharacterAsset::GetDefaultAppearanceId() const
{
	if (DefaultAppearanceId.IsValid()) { return DefaultAppearanceId; }
	if (const UCharacterAppearanceAsset* Loaded = DefaultAppearance.Get()) { return Loaded->GetId(); }
	if (!DefaultAppearance.IsNull() && UAssetManager::IsInitialized())
	{
		const FPrimaryAssetId AppearanceId = UAssetManager::Get().GetPrimaryAssetIdForPath(DefaultAppearance.ToSoftObjectPath());
		if (AppearanceId.PrimaryAssetType == UCharacterAppearanceAsset::GetAssetTypeStatic()) { return FRPGId(AppearanceId.PrimaryAssetName); }
	}
	return {};
}

TSoftObjectPtr<UCharacterAppearanceAsset> UCharacterAsset::GetDefaultAppearance() const
{
	if (GetModelMode() != ECharacterModelMode::Appearance) { return {}; }
	const FRPGId AppearanceId = GetDefaultAppearanceId();
	if (AppearanceId.IsValid())
	{
		if (AppearanceId.GetIdType() != UCharacterAppearanceAsset::GetAssetTypeStatic() || !UAssetManager::IsInitialized()) { return {}; }
		return TSoftObjectPtr<UCharacterAppearanceAsset>(UAssetManager::Get().GetPrimaryAssetPath(AppearanceId.ToPrimaryAssetId()));
	}
	return DefaultAppearance;
}

void UCharacterAsset::MigrateDefaultModelSource()
{
	if (!bModelSourceInitialized) { ModelMode = GetModelMode(); bModelSourceInitialized = true; }
	if (!DefaultAppearanceId.IsValid()) { DefaultAppearanceId = GetDefaultAppearanceId(); }
	if (DefaultAppearanceId.IsValid()) { DefaultAppearance.Reset(); }
}

FCharacterSaveData UCharacterAsset::GetDefaultData() const
{
	FCharacterSaveData Result = DefaultData;
	Result.Equipment.Slots = DefaultEquipment;
	Result.Equipment.bPendingInitialGrant = !DefaultEquipment.IsEmpty();
	Result.AppearanceId = {};
	if (GetModelMode() == ECharacterModelMode::Appearance) { Result.CharacterMesh = nullptr; }
	SetAbilitySavePolicy(Result.LearnedAbilities, true);
	return Result;
}

TArray<FAbilityData> UCharacterAsset::GetInnateAbilities() const
{
	TArray<FAbilityData> Result = InnateAbilities;
	SetAbilitySavePolicy(Result, false);
	return Result;
}

const FEquipmentSlotDefinition* UCharacterAsset::FindEquipmentSlot(FGameplayTag Slot) const
{
	return EquipmentSlots.FindByPredicate([Slot](const FEquipmentSlotDefinition& Entry) { return Entry.Slot == Slot; });
}

bool UCharacterAsset::ValidateEquipmentDefinitions(FString& OutError) const
{
	OutError.Reset();
	const UEquipmentSettings* Settings = GetDefault<UEquipmentSettings>();
	if (!Settings->ValidateSlots(OutError)) { return false; }
	TSet<FGameplayTag> Seen;
	for (const FEquipmentSlotDefinition& Slot : EquipmentSlots)
	{
		if (!Settings->IsSlotRegistered(Slot.Slot) || Seen.Contains(Slot.Slot) || !Slot.VisualTransform.IsValid())
		{
			OutError = TEXT("Character equipment requires unique slots registered in Equipment Settings and valid transforms.");
			return false;
		}
		Seen.Add(Slot.Slot);
	}
	for (const auto& Pair : DefaultEquipment)
	{
		if (!Seen.Contains(Pair.Key) || !Pair.Value.IsValid() || Pair.Value.GetRebuiltIdType() != TEXT("Item"))
		{
			OutError = TEXT("Default equipment requires a declared slot and an Item RPGId.");
			return false;
		}
	}
	return true;
}

bool UCharacterAsset::ValidateAbilityDefinitions(FString& OutError) const
{
	OutError.Reset();
	TSet<FRPGId> Seen;
	for (const TArray<FAbilityData>* List : { &DefaultData.LearnedAbilities, &InnateAbilities })
	{
		for (const FAbilityData& Ability : *List)
		{
			if (!Ability.AbilityId.IsValid() || Ability.Level < 1 || Seen.Contains(Ability.AbilityId))
			{
				OutError = FString::Printf(TEXT("Character abilities require unique valid IDs and positive levels: %s"),
					*Ability.AbilityId.ToString());
				return false;
			}
			Seen.Add(Ability.AbilityId);
		}
	}
	return true;
}

FCharacterStateTreeConfig UCharacterAsset::GetStateTreeConfig() const
{
	FCharacterStateTreeConfig Result = StateTreeConfig;
	// Also support native callers that populate the legacy property on newly created transient definitions.
	if (Result.Root.StateTree.IsNull()) { Result.Root.StateTree = StateTree; }
	return Result;
}

FCharacterSaveData UCharacterAsset::GetAttributesAtLevel(int32 Level) const
{
    FCharacterSaveData ResultData = GetDefaultData();
    if (GrowthTable.IsNull())
    {
        UE_LOG(LogTemp, Warning, TEXT("GrowthTable is not set in CharacterAsset for %s"), *GetName());
        return ResultData;
    }

    UCurveTable* Table = GrowthTable.LoadSynchronous();
    if (!Table)
    {
        UE_LOG(LogTemp, Warning, TEXT("Failed to load GrowthTable in CharacterAsset for %s"), *GetName());
        return ResultData;
    }

    for (auto& Pair : ResultData.Attributes)
    {
        FName RowName(Pair.Key.AttributeName);
        if (FRealCurve* Curve = Table->FindCurve(RowName, ""))
        {
            Pair.Value = Pair.Value * Curve->Eval(Level);
        }
        else
        {
            UE_LOG(LogTemp, Warning, TEXT("Row %s not found in GrowthTable for CharacterAsset %s"),
                *RowName.ToString(), *GetName());
        }
    }

    return ResultData;
}

FCharacterSaveData UCharacterAsset::GetDefaultLevelAttributes() const
{
    const float* DefaultLevel = DefaultData.Attributes.Find(ULevelAttributeSet::GetLevelAttribute());
    
    return GetAttributesAtLevel(DefaultLevel ? *DefaultLevel : 1.0f);
}

#if WITH_EDITOR
EDataValidationResult UCharacterAsset::IsDataValid(FDataValidationContext& Context) const
{
	const EDataValidationResult BaseResult = Super::IsDataValid(Context);
	FString EquipmentError;
	if (!ValidateEquipmentDefinitions(EquipmentError))
	{
		Context.AddError(FText::FromString(EquipmentError));
		return EDataValidationResult::Invalid;
	}
	for (const auto& Pair : DefaultEquipment)
	{
		const FEquipmentSlotDefinition* Slot = FindEquipmentSlot(Pair.Key);
		const UItemAsset* Item = Cast<UItemAsset>(URPGAssetLibrary::LoadAssetByRPGId(Pair.Value));
		if (!Slot || !Item || Item->IsInstanced() || !Item->MatchesEquipmentSlot(*Slot))
		{
			Context.AddError(FText::Format(NSLOCTEXT("Equipment", "InvalidDefaultEquipment",
				"Default equipment {0} could not be used in slot {1}. Select a counted item matching the slot and its required tags."),
				FText::FromName(Pair.Value.Id), FText::FromName(Pair.Key.GetTagName())));
			return EDataValidationResult::Invalid;
		}
	}
	if (GetModelMode() == ECharacterModelMode::Appearance)
	{
		UCharacterAppearanceAsset* Appearance = GetDefaultAppearance().LoadSynchronous();
		TArray<FSoftObjectPath> Paths;
		if (Appearance) { Appearance->GatherResourcePaths(Paths); }
		for (const FSoftObjectPath& Path : Paths) { Path.TryLoad(); }
		FString Error;
		if (!Appearance || (GetDefaultAppearanceId().IsValid() && Appearance->GetId() != GetDefaultAppearanceId()) || !Appearance->ValidateLoadedResources(Error))
		{
			Context.AddError(FText::FromString(!Error.IsEmpty() ? Error : TEXT("Default Appearance RPG Id is missing, invalid or could not be resolved.")));
			return EDataValidationResult::Invalid;
		}
	}
	FString AbilityError;
	if (!ValidateAbilityDefinitions(AbilityError))
	{
		Context.AddError(FText::FromString(AbilityError));
		return EDataValidationResult::Invalid;
	}
	const FCharacterStateTreeConfig Config = GetStateTreeConfig();
	if (Config.Root.StateTree.IsNull() && Config.LinkedOverrides.IsEmpty()) { return BaseResult; }
	// Editor validation may load definitions; the runtime builder remains load-free.
	Config.Root.StateTree.LoadSynchronous();
	for (const FRPGLinkedStateTreeOverride& Item : Config.LinkedOverrides)
	{
		if (Item.Mode == EStateTreeSlotMode::Replace) { Item.Reference.StateTree.LoadSynchronous(); }
	}
	FStateTreeReference Root;
	FStateTreeReferenceOverrides Overrides;
	FString Error;
	if (!Config.BuildReferences(Root, Overrides, Error))
	{
		Context.AddError(FText::FromString(Error));
		return EDataValidationResult::Invalid;
	}
	return BaseResult == EDataValidationResult::Invalid ? BaseResult : EDataValidationResult::Valid;
}

void UCharacterAsset::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
    NormalizeAbilityDefinitions();
    Super::PostEditChangeProperty(PropertyChangedEvent);

    const FName PropertyName = PropertyChangedEvent.Property ? PropertyChangedEvent.Property->GetFName() : NAME_None;
	if (PropertyName == TEXT("ModelMode") || PropertyName == TEXT("DefaultAppearanceId") ||
		PropertyChangedEvent.GetMemberPropertyName() == TEXT("DefaultAppearanceId"))
	{
		bModelSourceInitialized = true;
		if (PropertyName != TEXT("ModelMode")) { DefaultAppearance.Reset(); }
	}

    if (PropertyName == GET_MEMBER_NAME_CHECKED(UCharacterAsset, DefaultCapsuleHalfHeight))
    {
        DefaultCapsuleHalfHeight = FMath::Max3(0.f, DefaultCapsuleHalfHeight, DefaultCapsuleRadius);
    }
    else if (PropertyName == GET_MEMBER_NAME_CHECKED(UCharacterAsset, DefaultCapsuleRadius))
    {
        DefaultCapsuleRadius = FMath::Clamp(DefaultCapsuleRadius, 0.f, DefaultCapsuleHalfHeight);
    }
}

void UCharacterAsset::PostEditChangeChainProperty(FPropertyChangedChainEvent& PropertyChangedChainEvent)
{
    NormalizeAbilityDefinitions();
    Super::PostEditChangeChainProperty(PropertyChangedChainEvent);

    const FName PropertyName = PropertyChangedChainEvent.Property ? PropertyChangedChainEvent.Property->GetFName() : NAME_None;

}
#endif // WITH_EDITOR
