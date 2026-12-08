// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Assets/RPGPrimaryAsset.h"
#include "Characters/CharacterDataTypes.h"
#include "StructUtils/InstancedStruct.h"
#include "Characters/CharacterStateTreeConfig.h"
#include "CharacterAsset.generated.h"

class UStateTree;
class UCharacterAppearanceAsset;

UENUM(BlueprintType)
enum class ECharacterModelMode : uint8
{
	SkeletalMesh,
	Appearance
};

/**
 * The Character Asset class represents a character in the RPG game, including its properties, behavior, and default data.
 */
UCLASS()
class RPGCORE_API UCharacterAsset : public URPGPrimaryAsset
{
	GENERATED_BODY()
	DEFINE_ASSET_TYPE(Character, c)
	
protected:
	// Retained only for old authored assets; new authoring uses the RPG Id below.
	UPROPERTY(meta=(AssetBundles="Character"))
	TSoftObjectPtr<UCharacterAppearanceAsset> DefaultAppearance;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Appearance")
	ECharacterModelMode ModelMode = ECharacterModelMode::SkeletalMesh;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Appearance", meta=(IdType="Appearance", DisplayName="Default Appearance"))
	FRPGId DefaultAppearanceId;

	UPROPERTY()
	bool bModelSourceInitialized = false;

public:
	ECharacterModelMode GetModelMode() const;
	FRPGId GetDefaultAppearanceId() const;
	TSoftObjectPtr<UCharacterAppearanceAsset> GetDefaultAppearance() const;

private:
	void MigrateDefaultModelSource();

protected:

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Capsule")
	float DefaultCapsuleHalfHeight = 88.f;
	ASSET_PROP_GETTER(float, DefaultCapsuleHalfHeight)

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Capsule")
	float DefaultCapsuleRadius = 34.f;
	ASSET_PROP_GETTER(float, DefaultCapsuleRadius)

	/** Legacy serialized reference; migrated on load without requiring existing assets to be resaved immediately. */
	UPROPERTY(meta=(AssetBundles="Character"))
	TSoftObjectPtr<UStateTree> StateTree;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AI|StateTree")
	FCharacterStateTreeConfig StateTreeConfig;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Character", meta=(AssetBundles = "Character"))
	TSoftObjectPtr<UCurveTable> GrowthTable = nullptr;
	ASSET_PROP_GETTER(TSoftObjectPtr<UCurveTable>, GrowthTable)
	
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Character", meta=(AssetBundles = "UI"))
	TSoftObjectPtr<UTexture2D> Portrait = nullptr;
	ASSET_PROP_GETTER(TSoftObjectPtr<UTexture2D>, Portrait)

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Character")
	FCharacterSaveData DefaultData;

	// Initial roster status for new games. Default party members always start unlocked.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Character|Roster")
	bool bStartsUnlocked = false;

public:
	bool StartsUnlocked() const { return bStartsUnlocked; }

	// Initial learned records always persist; existing saved characters do not re-seed this list.
	FCharacterSaveData GetDefaultData() const;

protected:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Abilities", meta=(TitleProperty="AbilityId"))
	TArray<FAbilityData> InnateAbilities;

public:
	TArray<FAbilityData> GetInnateAbilities() const;
	bool ValidateAbilityDefinitions(FString& OutError) const;

	UFUNCTION(BlueprintPure, Category="Equipment")
	const TArray<FEquipmentSlotDefinition>& GetEquipmentSlots() const { return EquipmentSlots; }
	const FEquipmentSlotDefinition* FindEquipmentSlot(FGameplayTag Slot) const;
	bool ValidateEquipmentDefinitions(FString& OutError) const;

protected:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Equipment", meta=(TitleProperty="Slot"))
	TArray<FEquipmentSlotDefinition> EquipmentSlots;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Equipment", meta=(Categories="Equipment.Slot", IdType="Item"))
	TMap<FGameplayTag, FRPGId> DefaultEquipment;

protected:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Animation", meta=(AssetBundles = "Character"))
	TSoftObjectPtr<class UChooserTable> AnimationTable;
	ASSET_PROP_GETTER(TSoftObjectPtr<class UChooserTable>, AnimationTable)

public:
	virtual void PostLoad() override;
	virtual void PreSave(FObjectPreSaveContext SaveContext) override;
	FCharacterStateTreeConfig GetStateTreeConfig() const;
	TSoftObjectPtr<UStateTree> GetStateTree() const { return GetStateTreeConfig().Root.StateTree; }

	FCharacterSaveData GetAttributesAtLevel(int32 Level) const;
	FCharacterSaveData GetDefaultLevelAttributes() const;

private:
	void NormalizeAbilityDefinitions();

protected:
#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	virtual void PostEditChangeChainProperty(FPropertyChangedChainEvent& PropertyChangedChainEvent) override;
#endif // WITH_EDITOR
};
