// Copyright Ironic Studio. All Rights Reserved.
#include "Settings/EquipmentSettings.h"

bool UEquipmentSettings::IsSlotRegistered(FGameplayTag Slot) const
{
	return Slot.IsValid() && SlotTypes.Contains(Slot);
}

bool UEquipmentSettings::ValidateSlots(FString& OutError) const
{
	OutError.Reset();
	for (const auto& Pair : SlotTypes)
	{
		if (!Pair.Key.IsValid())
		{
			OutError = TEXT("Equipment Settings contains an empty slot tag.");
			return false;
		}
	}
	return true;
}
