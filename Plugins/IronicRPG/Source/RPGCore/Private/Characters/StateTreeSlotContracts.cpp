// Copyright Ironic Studio. All Rights Reserved.
#include "Characters/StateTreeSlotContracts.h"
EStateTreeSlotRequirement UStateTreeSlotContracts::GetRequirement(FGuid StateId) const
{
	for (const FStateTreeSlotContract& Slot : Slots)
	{
		if (Slot.StateId == StateId) { return Slot.Requirement; }
	}
	return EStateTreeSlotRequirement::Required;
}
