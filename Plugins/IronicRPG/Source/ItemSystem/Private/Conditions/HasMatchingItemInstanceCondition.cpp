// Copyright Ironic Studio. All Rights Reserved.
#include "Conditions/HasMatchingItemInstanceCondition.h"
#include "Inventory/InventorySubsystem.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"

bool UHasMatchingItemInstanceCondition::ExecuteCondition_Implementation() const
{
	const UObject* Context = GetContextObject();
	const UWorld* World = Context ? Context->GetWorld() : nullptr;
	const UGameInstance* GameInstance = Cast<UGameInstance>(Context);
	if (!GameInstance && World) { GameInstance = World->GetGameInstance(); }
	const auto* Inventory = UGameInstance::GetSubsystem<UInventorySubsystem>(GameInstance);
	return Inventory && Inventory->HasMatchingItemInstance(Requirement);
}

FText UHasMatchingItemInstanceCondition::GetConditionText_Implementation(bool bInverse) const
{
	const FText Format = bInverse
		? NSLOCTEXT("ItemSystem", "LacksItemInstance", "Does not hold {0} with tag {1}")
		: NSLOCTEXT("ItemSystem", "HasItemInstance", "Holds {0} with tag {1}");
	return FText::Format(Format, FText::FromName(Requirement.ItemId.Id), FText::FromName(Requirement.InteractionTag.GetTagName()));
}
