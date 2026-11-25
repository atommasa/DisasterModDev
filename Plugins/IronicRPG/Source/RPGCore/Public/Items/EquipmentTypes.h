// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "DataTypes/RPGId.h"
#include "EquipmentTypes.generated.h"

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
