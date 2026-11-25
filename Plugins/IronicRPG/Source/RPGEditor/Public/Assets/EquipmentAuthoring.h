// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "DataTypes/RPGId.h"

class IDetailLayoutBuilder;
class UCharacterAsset;

namespace EquipmentAuthoring
{
	struct FSlotRow
	{
		FGameplayTag Slot;
		FText Label;
		bool bRegistered = true;
	};

	TArray<FSlotRow> GetSlotRows(const UCharacterAsset& Character);
	bool SetSlotEnabled(UCharacterAsset& Character, FGameplayTag Slot, bool bEnabled);
	bool SetDefaultItem(UCharacterAsset& Character, FGameplayTag Slot, FRPGId ItemId);
	void CustomizeCharacter(IDetailLayoutBuilder& Layout);
	void Register();
	void Unregister();
}
