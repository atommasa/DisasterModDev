// Copyright Ironic Studio. All Rights Reserved.
#include "Inventory/InventorySubsystem.h"
#include "Assets/RPGAssetLibrary.h"

FInventoryResult UInventorySubsystem::GrantLoot(const FLootData& Loot, FItemInstanceData& GrantedInstance)
{
	GrantedInstance = {};
	const auto Check = CheckOperation(Loot.ItemId);
	if (!Check.IsSuccess()) { return Check; }
	const UItemAsset* Item = URPGAssetLibrary::GetRPGAsset<UItemAsset>(Loot.ItemId);
	FString Diagnostic;
	if (!Loot.ValidateItem(Item, Diagnostic)) { return FInventoryResult::Make(EInventoryResult::Failed, Diagnostic); }
	if (!Item->IsInstanced()) { return AddItem(Loot.ItemId, Loot.Amount); }

	FItemInstanceData Instance;
	const auto Created = CreateLootInstance(Loot, Instance);
	if (!Created.IsSuccess()) { return Created; }
	const auto Received = ReceiveItemInstance(Instance);
	if (Received.IsSuccess()) { GrantedInstance = Instance; }
	return Received;
}

FInventoryResult UInventorySubsystem::CreateLootInstance(const FLootData& Loot, FItemInstanceData& Instance) const
{
	Instance = {};
	const auto Check = CheckOperation(Loot.ItemId);
	if (!Check.IsSuccess()) { return Check; }
	const UItemAsset* Item = URPGAssetLibrary::GetRPGAsset<UItemAsset>(Loot.ItemId);
	FString Diagnostic;
	if (!Loot.ValidateItem(Item, Diagnostic)) { return FInventoryResult::Make(EInventoryResult::Failed, Diagnostic); }
	if (!Item->IsInstanced())
	{
		return FInventoryResult::Make(EInventoryResult::Failed, TEXT("Creating an instance requires an instanced item."));
	}
	do { Instance.InstanceId = FGuid::NewGuid(); } while (ItemInstances.Contains(Instance.InstanceId));
	Instance.ItemId = Loot.ItemId;
	Instance.InteractionTag = Loot.InteractionTag;
	return {};
}

FInventoryResult UInventorySubsystem::ReceiveItemInstance(const FItemInstanceData& Instance)
{
	const auto Check = CheckOperation(Instance.ItemId);
	if (!Check.IsSuccess()) { return Check; }
	const UItemAsset* Item = URPGAssetLibrary::GetRPGAsset<UItemAsset>(Instance.ItemId);
	if (!Item || !Item->IsInstanced() || !Instance.InstanceId.IsValid())
	{
		return FInventoryResult::Make(EInventoryResult::Failed, TEXT("Receiving an instance requires a valid GUID and loaded instanced item."));
	}
	if (ItemInstances.Contains(Instance.InstanceId) || ItemCounts.Contains(Instance.ItemId))
	{
		return FInventoryResult::Make(EInventoryResult::Failed, TEXT("Instance is already held or this item has legacy counted stock."));
	}
	FString Diagnostic;
	if (!Item->ValidateDefinition(Diagnostic)) { return FInventoryResult::Make(EInventoryResult::Failed, Diagnostic); }

	TGuardValue<bool> Guard(bMutating, true);
	const FItemInstanceData Record = Instance;
	ItemInstances.Add(Record.InstanceId, Record);
	OnItemInstanceChanged.Broadcast(Record, EInventoryChangeReason::Acquired);
	OnInventoryViewChanged.Broadcast();
	auto Result = FInventoryResult::Make(EInventoryResult::Success, FString(), 1);
	Result.InstanceId = Record.InstanceId;
	return Result;
}

FInventoryResult UInventorySubsystem::RemoveItemInstance(FGuid InstanceId)
{
	FItemInstanceData Instance;
	if (!GetItemInstance(InstanceId, Instance))
	{
		return FInventoryResult::Make(EInventoryResult::Failed, TEXT("Item instance is not held."));
	}
	const auto Check = CheckOperation(Instance.ItemId);
	if (!Check.IsSuccess()) { return Check; }

	TGuardValue<bool> Guard(bMutating, true);
	ItemInstances.Remove(InstanceId);
	OnItemInstanceChanged.Broadcast(Instance, EInventoryChangeReason::Removed);
	OnInventoryViewChanged.Broadcast();
	return FInventoryResult::Make(EInventoryResult::Success, FString(), -1);
}

FInventoryResult UInventorySubsystem::UseItemInstance(FGuid InstanceId, const FItemUseContext& Context)
{
	FItemUseContext UseContext = Context;
	if (!GetItemInstance(InstanceId, UseContext.Instance))
	{
		return FInventoryResult::Make(EInventoryResult::Failed, TEXT("Item instance is not held."));
	}
	const auto Check = CheckOperation(UseContext.Instance.ItemId);
	if (!Check.IsSuccess()) { return Check; }
	const FRPGId ItemId = UseContext.Instance.ItemId;
	return ExecuteItemUse(ItemId, MoveTemp(UseContext));
}

bool UInventorySubsystem::GetItemInstance(FGuid InstanceId, FItemInstanceData& Instance) const
{
	const FItemInstanceData* Found = ItemInstances.Find(InstanceId);
	Instance = Found ? *Found : FItemInstanceData();
	return Found != nullptr;
}

TArray<FItemInstanceData> UInventorySubsystem::GetItemInstances() const
{
	TArray<FItemInstanceData> Result;
	ItemInstances.GenerateValueArray(Result);
	return Result;
}

TArray<FItemInstanceData> UInventorySubsystem::FindMatchingItemInstances(const FItemInteractionRequirement& Requirement) const
{
	TArray<FItemInstanceData> Result;
	for (const auto& Pair : ItemInstances)
	{
		if (Requirement.Matches(Pair.Value)) { Result.Add(Pair.Value); }
	}
	return Result;
}

bool UInventorySubsystem::HasMatchingItemInstance(const FItemInteractionRequirement& Requirement) const
{
	for (const auto& Pair : ItemInstances)
	{
		if (Requirement.Matches(Pair.Value)) { return true; }
	}
	return false;
}
