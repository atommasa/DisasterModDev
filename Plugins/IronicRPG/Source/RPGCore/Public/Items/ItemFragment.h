// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "GameplayTagContainer.h"
#include "Abilities/AbilityDataTypes.h"
#include "Items/ItemInstanceTypes.h"
#include "ItemFragment.generated.h"

class UItemAsset;
class UStaticMesh;

USTRUCT(BlueprintType)
struct RPGCORE_API FItemUseContext
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Item")
	TObjectPtr<AActor> User = nullptr;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Item")
	TObjectPtr<AActor> Target = nullptr;

	// Populated by the inventory from its authoritative record.
	UPROPERTY(BlueprintReadOnly, Category="Item")
	FItemInstanceData Instance;

};

// A fresh action is created per use. Failure must leave no external side effects.
UCLASS(Abstract, Blueprintable)
class RPGCORE_API UItemUseAction : public UObject
{
	GENERATED_BODY()

public:
	virtual UWorld* GetWorld() const override { return IsTemplate() || !GetOuter() ? nullptr : GetOuter()->GetWorld(); }

	UFUNCTION(BlueprintNativeEvent, Category="Item")
	bool Execute(const UItemAsset* Item, const FItemUseContext& Context);
	virtual bool Execute_Implementation(const UItemAsset* Item, const FItemUseContext& Context) { return false; }

};

// Shared definition data; never store mutable item state here.
UCLASS(Abstract, BlueprintType, Blueprintable, EditInlineNew, DefaultToInstanced)
class RPGCORE_API UItemFragment : public UObject
{
	GENERATED_BODY()
};

UCLASS(DisplayName="Item World Visual")
class RPGCORE_API UItemFragment_WorldVisual : public UItemFragment
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Visual")
	TSoftObjectPtr<UStaticMesh> Mesh;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Visual")
	FName AttachSocketName;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Visual")
	bool bCanBeDropped = true;

};

UCLASS(DisplayName="Item Use")
class RPGCORE_API UItemFragment_Use : public UItemFragment
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Use")
	TSubclassOf<UItemUseAction> ActionClass;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Use")
	bool bConsumeOnSuccess = true;

};

UCLASS(DisplayName="Item Equippable")
class RPGCORE_API UItemFragment_Equippable : public UItemFragment
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Equipment", meta=(Categories="Equipment.Slot", EquipmentSlotReference))
	FGameplayTagContainer AllowedSlots;

	// Item types and traits used by the wearer's slot requirements.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Equipment", meta=(Categories="Equipment.Compatibility"))
	FGameplayTagContainer EquipmentTags;

};

USTRUCT(BlueprintType)
struct RPGCORE_API FItemAttributeModifier
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Attribute")
	FGameplayAttribute Attribute;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Attribute")
	float Magnitude = 0.f;

public:
	bool operator==(const FItemAttributeModifier& Other) const { return Attribute == Other.Attribute && Magnitude == Other.Magnitude; }
};

UCLASS(DisplayName = "Item Attributes")
class RPGCORE_API UItemFragment_Attributes : public UItemFragment
{
	GENERATED_BODY()

public:
	// Equipment uses wearer base values at level 1. Only additive operations are supported.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Attribute", meta=(TitleProperty="ModifiedAttribute"))
	TArray<FAbilityModifierFormula> ModifierFormulas;

	// Serialized legacy flat values are promoted on load without resaving the asset.
	UPROPERTY()
	TArray<FItemAttributeModifier> Modifiers;

	UPROPERTY(BlueprintReadOnly, Category="Attribute|Legacy")
	bool bIsSaveable = false;

public:
	virtual void PostLoad() override;
	bool ValidateModifiers(FString& OutError) const;
};
