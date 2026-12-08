// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "DataTypes/RPGId.h"
#include "EquipmentTypes.generated.h"

UENUM(BlueprintType)
enum class EEquipmentTagMatchMode : uint8
{
	All UMETA(ToolTip="The item must match every required tag."),
	Any UMETA(ToolTip="The item must match at least one required tag.")
};

USTRUCT(BlueprintType)
struct RPGCORE_API FEquipmentSlotDefinition
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Equipment", meta=(Categories="Equipment.Slot"))
	FGameplayTag Slot;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Equipment")
	FName SocketName;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Equipment")
	FTransform VisualTransform = FTransform::Identity;

	// Empty requirements allow any item that supports this slot.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Equipment", meta=(Categories="Equipment.Compatibility"))
	FGameplayTagContainer RequiredItemTags;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Equipment")
	EEquipmentTagMatchMode TagMatchMode = EEquipmentTagMatchMode::All;
};

USTRUCT(BlueprintType)
struct RPGCORE_API FEquipmentSaveData
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, SaveGame, Category="Equipment", meta=(Categories="Equipment.Slot", IdType="Item"))
	TMap<FGameplayTag, FRPGId> Slots;

	// Only newly authored character defaults request an initial grant. Missing legacy fields remain false.
	UPROPERTY(SaveGame)
	bool bPendingInitialGrant = false;

public:
	bool operator==(const FEquipmentSaveData& Other) const
	{
		return bPendingInitialGrant == Other.bPendingInitialGrant && Slots.OrderIndependentCompareEqual(Other.Slots);
	}
};

USTRUCT(BlueprintType)
struct RPGCORE_API FEquipmentAssignment
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Equipment")
	FRPGId CharacterId;

	UPROPERTY(BlueprintReadOnly, Category="Equipment")
	FGameplayTag Slot;
};

/** Free copies and assignments of one counted item in the shared inventory. */
USTRUCT(BlueprintType)
struct RPGCORE_API FEquipmentInventoryEntry
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Equipment")
	int32 AvailableQuantity = 0;

	UPROPERTY(BlueprintReadOnly, Category="Equipment")
	TArray<FEquipmentAssignment> Assignments;
};
