// Copyright Ironic Studio. All Rights Reserved.
#include "Equipment/EquipmentAsyncAction.h"
#include "Controllers/PlayerActionPolicy.h"
#include "Equipment/EquipmentLoading.h"
#include "GameFramework/PlayerController.h"

UEquipmentAsyncAction* UEquipmentAsyncAction::RequestEquipItem(UInventorySubsystem* InInventory,
	FRPGId InCharacterId, FGameplayTag InSlot, FRPGId InItemId, APlayerController* RequestingPlayer)
{
	UEquipmentAsyncAction* Action = NewObject<UEquipmentAsyncAction>();
	Action->Inventory = InInventory;
	Action->CharacterId = InCharacterId;
	Action->ItemId = InItemId;
	Action->Slot = InSlot;
	Action->Revision = InInventory ? InInventory->GetStateRevision() : 0;
	if (RequestingPlayer) { Action->PlayerRequest.Emplace(RequestingPlayer); }
	if (InInventory) { Action->RegisterWithGameInstance(InInventory->GetGameInstance()); }
	return Action;
}

void UEquipmentAsyncAction::Activate()
{
	if (bActivated || bFinished) { return; }
	bActivated = true;
	if (!CanEditEquipment()) { return; }
	if (!Inventory || !Inventory->IsReady())
	{
		Finish(FInventoryResult::Make(EInventoryResult::Failed, TEXT("Inventory is not ready."))); return;
	}
	if (Inventory->GetStateRevision() != Revision)
	{
		Finish(FInventoryResult::Make(EInventoryResult::Cancelled, TEXT("Inventory state was replaced."))); return;
	}
	if (CharacterId.GetRebuiltIdType() != TEXT("Character") || ItemId.GetRebuiltIdType() != TEXT("Item") || !Slot.IsValid())
	{
		Finish(FInventoryResult::Make(EInventoryResult::Failed, TEXT("Character, item or slot is invalid."))); return;
	}
	TWeakObjectPtr<UEquipmentAsyncAction> WeakThis(this);
	EquipmentLoading::Load({ CharacterId, ItemId }, [WeakThis](TArray<UObject*>)
	{
		UEquipmentAsyncAction* Action = WeakThis.Get();
		if (!Action || Action->bFinished) { return; }
		if (!Action->Inventory || Action->Inventory->GetStateRevision() != Action->Revision)
		{
			Action->Finish(FInventoryResult::Make(EInventoryResult::Cancelled, TEXT("Inventory state was replaced."))); return;
		}
		if (!Action->CanEditEquipment()) { return; }
		Action->bCommitting = true;
		Action->Finish(Action->Inventory->EquipItem(Action->CharacterId, Action->Slot, Action->ItemId));
	});
}

bool UEquipmentAsyncAction::CanEditEquipment()
{
	if (!PlayerRequest.IsSet()) { return true; }
	const FPlayerActionAvailability Availability = UPlayerActionLibrary::GetPlayerActionAvailability(PlayerRequest->Get(), RPGPlayerActions::EditEquipment);
	if (Availability.bAllowed) { return true; }
	Finish(FInventoryResult::Make(EInventoryResult::Cancelled, Availability.Reason.ToString()));
	return false;
}

void UEquipmentAsyncAction::Cancel()
{
	if (!bCommitting) { Finish(FInventoryResult::Make(EInventoryResult::Cancelled, TEXT("Equipment request cancelled."))); }
}

void UEquipmentAsyncAction::Finish(FInventoryResult Result)
{
	if (bFinished) { return; }
	bFinished = true;
	Completed.Broadcast(Result);
	SetReadyToDestroy();
}
