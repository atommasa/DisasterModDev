// Copyright Ironic Studio. All Rights Reserved.


#include "Items/LootTable.h"
#include "Items/ItemAsset.h"

bool FLootData::ValidateItem(const UItemAsset* Item, FString& Diagnostic) const
{
	Diagnostic.Reset();
	if (!Item || Item->GetId() != ItemId || Amount <= 0)
	{
		Diagnostic = TEXT("Loot requires a loaded item definition and a positive amount.");
		return false;
	}
	if (Item->IsInstanced() && Amount != 1)
	{
		Diagnostic = TEXT("An instanced loot entry grants one item. Add another entry for another instance.");
		return false;
	}
	if (!Item->IsInstanced() && InteractionTag.IsValid())
	{
		Diagnostic = TEXT("Only instanced loot can have an interaction tag.");
		return false;
	}
	return Item->ValidateDefinition(Diagnostic);
}

