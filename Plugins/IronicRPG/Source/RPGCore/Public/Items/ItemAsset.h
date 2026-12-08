// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Assets/RPGPrimaryAsset.h"
#include "GameplayTagContainer.h"
#include "Items/EquipmentTypes.h"
#include "Items/ItemFragment.h"
#include "ItemAsset.generated.h"

UENUM(BlueprintType)
enum class EItemStorageMode : uint8
{
	Counted,
	Instanced
};

UCLASS()
class RPGCORE_API UItemAsset : public URPGPrimaryAsset
{
	GENERATED_BODY()
	DEFINE_ASSET_TYPE(Item, i)

public:
	UFUNCTION(BlueprintPure, Category="Item", meta=(DeterminesOutputType="FragmentClass"))
	UItemFragment* FindFragmentByClass(TSubclassOf<UItemFragment> FragmentClass) const;

	UFUNCTION(BlueprintPure, Category="Equipment")
	bool MatchesEquipmentSlot(const FEquipmentSlotDefinition& Slot) const;

	bool ValidateDefinition(FString& Diagnostic) const;
	bool IsInstanced() const { return StorageMode == EItemStorageMode::Instanced; }

	UFUNCTION(BlueprintGetter, Category="Item")
	bool IsStackable() const { return !IsInstanced() && bStackable; }

#if WITH_EDITOR
	virtual EDataValidationResult IsDataValid(FDataValidationContext& Context) const override;
#endif

public:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Item")
	TObjectPtr<UTexture2D> Icon = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Item", meta=(Categories="Item.Category"))
	FGameplayTagContainer CategoryTags;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Item", AssetRegistrySearchable)
	EItemStorageMode StorageMode = EItemStorageMode::Counted;

	// Presentation preference for counted items.
	UPROPERTY(EditDefaultsOnly, BlueprintGetter=IsStackable, Category="Item",
		meta=(EditCondition="StorageMode == EItemStorageMode::Counted", EditConditionHides))
	bool bStackable = true;

	UPROPERTY(EditDefaultsOnly, Instanced, BlueprintReadOnly, Category="Item")
	TArray<TObjectPtr<UItemFragment>> Fragments;
};
