// Copyright Ironic Studio. All Rights Reserved.
#include "Inventory/InventoryItemAsyncAction.h"
#include "Assets/RPGAssetLibrary.h"

UInventoryItemAsyncAction* UInventoryItemAsyncAction::RequestItemOperation(UInventorySubsystem* InInventory, EInventoryOperation InOperation,
	FRPGId InItemId, int32 InQuantity, const FItemUseContext& InContext)
{
	UInventoryItemAsyncAction* Action = NewObject<UInventoryItemAsyncAction>();
	Action->Inventory = InInventory;
	Action->Operation = InOperation;
	Action->ItemId = InItemId;
	Action->Quantity = InQuantity;
	Action->Context = InContext;
	Action->Revision = InInventory ? InInventory->GetStateRevision() : 0;
	if (InInventory) { Action->RegisterWithGameInstance(InInventory->GetGameInstance()); }
	return Action;
}

UInventoryItemAsyncAction* UInventoryItemAsyncAction::RequestGrantLoot(UInventorySubsystem* Inventory, const FLootData& Loot)
{
	auto* Action = RequestItemOperation(Inventory, EInventoryOperation::Add, Loot.ItemId, Loot.Amount, {});
	Action->Loot = Loot;
	Action->bGrantLoot = true;
	return Action;
}

UInventoryItemAsyncAction* UInventoryItemAsyncAction::RequestUseItemInstance(UInventorySubsystem* Inventory, FGuid InstanceId,
	const FItemUseContext& Context)
{
	FItemInstanceData Instance;
	if (Inventory) { Inventory->GetItemInstance(InstanceId, Instance); }
	auto* Action = RequestItemOperation(Inventory, EInventoryOperation::Use, Instance.ItemId, 1, Context);
	Action->InstanceId = InstanceId;
	Action->bUseInstance = true;
	return Action;
}

void UInventoryItemAsyncAction::Activate()
{
	if (bActivated || bFinished) { return; }
	bActivated = true;
	if (!Inventory || !Inventory->IsReady())
	{
		Finish(FInventoryResult::Make(EInventoryResult::Failed, TEXT("Inventory is not ready."))); return;
	}
	if (Inventory->GetStateRevision() != Revision)
	{
		Finish(FInventoryResult::Make(EInventoryResult::Cancelled, TEXT("Inventory state was replaced."))); return;
	}
	if (Quantity <= 0 || (Operation == EInventoryOperation::Use && Quantity != 1))
	{
		Finish(FInventoryResult::Make(EInventoryResult::Failed, TEXT("Use requires one item; other quantities must be positive."))); return;
	}
	if (!ItemId.IsValid() || ItemId.GetRebuiltIdType() != UItemAsset::GetAssetTypeStatic())
	{
		Finish(FInventoryResult::Make(EInventoryResult::Failed, TEXT("A valid Item RPGId is required."))); return;
	}
	if (Operation == EInventoryOperation::Remove)
	{
		bCommitting = true;
		Finish(Inventory->RemoveItem(ItemId, Quantity));
		return;
	}
	TWeakObjectPtr<UInventoryItemAsyncAction> WeakThis(this);
	URPGAssetLibrary::LoadAssetByRPGIdAsync(ItemId, {}, [WeakThis](URPGPrimaryAsset* Definition)
	{
		UInventoryItemAsyncAction* Action = WeakThis.Get();
		if (!Action || Action->bFinished) { return; }
		if (!Action->Inventory || Action->Inventory->GetStateRevision() != Action->Revision)
		{
			Action->Finish(FInventoryResult::Make(EInventoryResult::Cancelled, TEXT("Inventory state was replaced."))); return;
		}
		if (!Cast<UItemAsset>(Definition))
		{
			Action->Finish(FInventoryResult::Make(EInventoryResult::Failed, TEXT("Item definition could not be loaded."))); return;
		}
		Action->bCommitting = true;
		if (Action->bGrantLoot)
		{
			FItemInstanceData Instance;
			Action->Finish(Action->Inventory->GrantLoot(Action->Loot, Instance));
			return;
		}
		if (Action->bUseInstance)
		{
			Action->Finish(Action->Inventory->UseItemInstance(Action->InstanceId, Action->Context));
			return;
		}
		Action->Finish(Action->Operation == EInventoryOperation::Add
			? Action->Inventory->AddItem(Action->ItemId, Action->Quantity)
			: Action->Inventory->UseItem(Action->ItemId, Action->Context));
	});
}

void UInventoryItemAsyncAction::Cancel()
{
	if (!bCommitting) { Finish(FInventoryResult::Make(EInventoryResult::Cancelled, TEXT("Operation cancelled."))); }
}
void UInventoryItemAsyncAction::Finish(FInventoryResult Result)
{
	if (bFinished) { return; }
	bFinished = true;
	Completed.Broadcast(Result);
	SetReadyToDestroy();
}
