// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Engine/DeveloperSettings.h"
#include "GameplayTagContainer.h"
#include "EquipmentSettings.generated.h"

/** Project-wide equipment slot types. Character assets configure their supported subset. */
UCLASS(config=IronicRPG, defaultconfig, meta=(DisplayName="Equipment"))
class RPGCORE_API UEquipmentSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	bool IsSlotRegistered(FGameplayTag Slot) const;
	bool ValidateSlots(FString& OutError) const;
	virtual FName GetCategoryName() const override { return TEXT("Ironic"); }

public:
	// Keys are stable identities used by items and saves; values are editor-facing labels.
	UPROPERTY(EditAnywhere, config, Category="Equipment", meta=(Categories="Equipment.Slot"))
	TMap<FGameplayTag, FText> SlotTypes;
};
