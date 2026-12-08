// Copyright Ironic Studio. All Rights Reserved.

#include "Inventory/InventorySubsystem.h"
#include "Assets/RPGAssetLibrary.h"
#include "SaveGameSubsystem.h"
#include "UObject/StrongObjectPtr.h"
#include "Engine/GameInstance.h"
#include "Characters/BaseCharacter.h"
#include "CharacterSubsystem.h"

FInventoryResult FInventoryResult::Make(EInventoryResult InCode, const FString& Message, int32 Delta)
{
	FInventoryResult Result;
	Result.Code = InCode;
	Result.Diagnostic = Message;
	Result.QuantityChanged = Delta;
	return Result;
}

bool UInventorySubsystem::IsReady() const
{
	if (!IsEquipmentReady() || bMutating) { return false; }
	const UGameInstance* GI = GetGameInstance();
	const USaveGameSubsystem* Save = GI ? GI->GetSubsystem<USaveGameSubsystem>() : nullptr;
	return !Save || Save->PendingSubsystems.IsEmpty();
}

FInventoryResult UInventorySubsystem::CheckOperation(FRPGId ItemId) const
{
	if (!IsReady()) { return FInventoryResult::Make(EInventoryResult::Failed, TEXT("Inventory is busy or not ready.")); }
	if (!ItemId.IsValid() || ItemId.GetRebuiltIdType() != UItemAsset::GetAssetTypeStatic())
	{
		return FInventoryResult::Make(EInventoryResult::Failed, TEXT("A valid Item RPGId is required."));
	}
	return FInventoryResult();
}

int32 UInventorySubsystem::GetItemCount(FRPGId ItemId) const { return ItemCounts.FindRef(ItemId); }

TMap<FRPGId, int32> UInventorySubsystem::GetAvailableInventorySnapshot() const
{
	TMap<FRPGId, int32> Available;
	Available.Reserve(ItemCounts.Num());
	for (const TPair<FRPGId, int32>& Pair : ItemCounts)
	{
		Available.Add(Pair.Key, GetAvailableItemCount(Pair.Key));
	}
	return Available;
}

bool UInventorySubsystem::UseItemReference(FRPGId ItemId, FGuid InstanceId, const FItemUseContext& Context, FString& Diagnostic)
{
	FInventoryResult Result;
	if (InstanceId.IsValid())
	{
		const FItemInstanceData* Instance = ItemInstances.Find(InstanceId);
		Result = Instance && Instance->ItemId == ItemId ? UseItemInstance(InstanceId, Context)
			: FInventoryResult::Make(EInventoryResult::Failed, TEXT("The selected item instance is no longer available."));
	}
	else
	{
		Result = UseItem(ItemId, Context);
	}
	Diagnostic = MoveTemp(Result.Diagnostic);
	return Result.IsSuccess();
}

void UInventorySubsystem::CommitCount(FRPGId ItemId, int32 NewCount, EInventoryChangeReason Reason)
{
	const int32 OldCount = GetItemCount(ItemId);
	if (NewCount > 0) { ItemCounts.Add(ItemId, NewCount); }
	else { ItemCounts.Remove(ItemId); }
	OnItemCountChanged.Broadcast(ItemId, OldCount, NewCount, Reason);
	OnInventoryViewChanged.Broadcast();
}

FInventoryResult UInventorySubsystem::AddItem(FRPGId ItemId, int32 Quantity)
{
	FInventoryResult Result = CheckOperation(ItemId);
	if (!Result.IsSuccess()) { return Result; }
	if (Quantity <= 0) { return FInventoryResult::Make(EInventoryResult::Failed, TEXT("Quantity must be positive.")); }
	const UItemAsset* Item = URPGAssetLibrary::GetRPGAsset<UItemAsset>(ItemId);
	if (!Item) { return FInventoryResult::Make(EInventoryResult::Failed, TEXT("Use Request Item Operation to load this definition.")); }
	if (Item->IsInstanced()) { return FInventoryResult::Make(EInventoryResult::Failed, TEXT("Use Grant Loot for instanced items.")); }
	FString Diagnostic;
	if (!Item->ValidateDefinition(Diagnostic)) { return FInventoryResult::Make(EInventoryResult::Failed, Diagnostic); }
	for (const auto& Pair : ItemInstances)
	{
		if (Pair.Value.ItemId == ItemId)
		{
			return FInventoryResult::Make(EInventoryResult::Failed, TEXT("Existing instances must be migrated before granting counted stock."));
		}
	}
	const int32 Count = GetItemCount(ItemId);
	if (Quantity > MAX_int32 - Count) { return FInventoryResult::Make(EInventoryResult::Failed, TEXT("Item count would overflow.")); }
	TGuardValue<bool> Guard(bMutating, true);
	CommitCount(ItemId, Count + Quantity, EInventoryChangeReason::Acquired);
	return FInventoryResult::Make(EInventoryResult::Success, FString(), Quantity);
}

FInventoryResult UInventorySubsystem::RemoveItem(FRPGId ItemId, int32 Quantity)
{
	FInventoryResult Result = CheckOperation(ItemId);
	if (!Result.IsSuccess()) { return Result; }
	if (Quantity <= 0) { return FInventoryResult::Make(EInventoryResult::Failed, TEXT("Quantity must be positive.")); }
	if (const auto* Item = URPGAssetLibrary::GetRPGAsset<UItemAsset>(ItemId); Item && Item->IsInstanced())
	{
		return FInventoryResult::Make(EInventoryResult::Failed, TEXT("Remove instanced items by InstanceId."));
	}
	const int32 Count = GetItemCount(ItemId);
	if (GetAvailableItemCount(ItemId) < Quantity)
	{
		return FInventoryResult::Make(EInventoryResult::Failed, TEXT("Not enough unequipped items."));
	}
	TGuardValue<bool> Guard(bMutating, true);
	CommitCount(ItemId, Count - Quantity, EInventoryChangeReason::Removed);
	return FInventoryResult::Make(EInventoryResult::Success, FString(), -Quantity);
}

FInventoryResult UInventorySubsystem::UseItem(FRPGId ItemId, const FItemUseContext& Context)
{
	FInventoryResult Result = CheckOperation(ItemId);
	if (!Result.IsSuccess()) { return Result; }
	if (GetAvailableItemCount(ItemId) < 1)
	{
		return FInventoryResult::Make(EInventoryResult::Failed, TEXT("No unequipped item is available."));
	}
	FItemUseContext UseContext = Context;
	UseContext.Instance = {};
	return ExecuteItemUse(ItemId, MoveTemp(UseContext));
}

FInventoryResult UInventorySubsystem::ExecuteItemUse(FRPGId ItemId, FItemUseContext Context)
{
	const UItemAsset* Item = URPGAssetLibrary::GetRPGAsset<UItemAsset>(ItemId);
	if (!Item) { return FInventoryResult::Make(EInventoryResult::Failed, TEXT("Item definition is not loaded.")); }
	const bool bInstanced = Context.Instance.InstanceId.IsValid();
	if (Item->IsInstanced() != bInstanced)
	{
		return FInventoryResult::Make(EInventoryResult::Failed, TEXT("Item use must match its storage mode."));
	}
	FString Diagnostic;
	if (!Item->ValidateDefinition(Diagnostic)) { return FInventoryResult::Make(EInventoryResult::Failed, Diagnostic); }
	const UItemFragment_Use* Use = Cast<UItemFragment_Use>(Item->FindFragmentByClass(UItemFragment_Use::StaticClass()));
	if (!Use) { return FInventoryResult::Make(EInventoryResult::Failed, TEXT("Item has no use fragment.")); }
	if (!IsValid(Context.User) || !IsValid(Context.Target) || Context.User->GetGameInstance() != GetGameInstance()
		|| Context.Target->GetGameInstance() != GetGameInstance())
	{
		return FInventoryResult::Make(EInventoryResult::Failed, TEXT("User and target must belong to this GameInstance."));
	}
	TGuardValue<bool> Guard(bMutating, true);
	const FItemInteractionRequirement* Requirement = nullptr;
	for (const auto* Component : TInlineComponentArray<UActorComponent*>(Context.Target))
	{
		const auto* Provider = Cast<IItemInteractionRequirementProvider>(Component);
		const auto* Candidate = Provider ? Provider->GetItemInteractionRequirement() : nullptr;
		if (!Candidate) { continue; }
		if (Requirement)
		{
			return FInventoryResult::Make(EInventoryResult::Failed, TEXT("The target has multiple item requirements."));
		}
		Requirement = Candidate;
	}
	if (Requirement || Context.Instance.InteractionTag.IsValid())
	{
		if (!bInstanced || !Requirement)
		{
			return FInventoryResult::Make(EInventoryResult::Failed, TEXT("Tagged item use requires a target item requirement."));
		}
		if (!Requirement->Matches(Context.Instance))
		{
			return FInventoryResult::Make(EInventoryResult::Failed, FString::Printf(TEXT("Target requires %s with tag %s."),
				*Requirement->ItemId.ToString(), *Requirement->InteractionTag.ToString()));
		}
	}
	TStrongObjectPtr<UItemAsset> RetainedItem(const_cast<UItemAsset*>(Item));
	TStrongObjectPtr<UItemUseAction> Action(NewObject<UItemUseAction>(this, Use->ActionClass));
	const bool bConsume = Use->bConsumeOnSuccess;
	if (!Action->Execute(Item, Context))
	{
		return FInventoryResult::Make(EInventoryResult::Failed, TEXT("Use action rejected the operation."));
	}
	if (bConsume && bInstanced)
	{
		ItemInstances.Remove(Context.Instance.InstanceId);
		OnItemInstanceChanged.Broadcast(Context.Instance, EInventoryChangeReason::Used);
		OnInventoryViewChanged.Broadcast();
	}
	else if (bConsume)
	{
		CommitCount(ItemId, GetItemCount(ItemId) - 1, EInventoryChangeReason::Used);
	}
	OnItemUsed.Broadcast(ItemId, Context);
	return FInventoryResult::Make(EInventoryResult::Success, FString(), bConsume ? -1 : 0);
}

FName UInventorySubsystem::GetSaveModuleType() const { return FInventorySaveData::StaticStruct()->GetFName(); }

void UInventorySubsystem::SaveDataTo(FInstancedStruct& SaveData)
{
	FInventorySaveData Data;
	Data.SchemaVersion = 2;
	Data.ItemCounts = ItemCounts;
	Data.ItemInstances = ItemInstances;
	SaveData.InitializeAs<FInventorySaveData>(Data);
}

void UInventorySubsystem::LoadDataFrom(const FInstancedStruct& SaveData)
{
	USaveGameSubsystem* Save = GetGameInstance() ? GetGameInstance()->GetSubsystem<USaveGameSubsystem>() : nullptr;
	const uint32 Request = Save ? Save->GetPendingProviderLoadRequest(this) : 0;
	const FInventorySaveData* Data = SaveData.GetPtr<FInventorySaveData>();
	bool bValid = !SaveData.IsValid() || (Data && (Data->SchemaVersion == 2 || (Data->SchemaVersion == 1 && Data->ItemInstances.IsEmpty())));
	if (Data)
	{
		for (const auto& Pair : Data->ItemInstances)
		{
			const auto& Instance = Pair.Value;
			bValid &= Pair.Key.IsValid() && Pair.Key == Instance.InstanceId && Instance.ItemId.IsValid() &&
				Instance.ItemId.GetRebuiltIdType() == UItemAsset::GetAssetTypeStatic() && !Data->ItemCounts.Contains(Instance.ItemId);
		}
		for (const auto& Pair : Data->ItemCounts)
		{
			bValid &= Pair.Key.IsValid() && Pair.Key.GetRebuiltIdType() == UItemAsset::GetAssetTypeStatic() && Pair.Value > 0;
		}
	}
	if (bMutating || !bValid)
	{
		bLoadFailed = true;
		++StateRevision;
		if (Save) { Save->ReportProviderLoadFailed(this, Request, TEXT("Inventory data is invalid or a mutation is active.")); }
		return;
	}
	++StateRevision;
	++EquipmentRevision;
	bEquipmentLoading = false;
	bEquipmentInvalid = false;
	EquipmentAssets.Reset();
	bLoadFailed = false;
	{
		TGuardValue<bool> Guard(bMutating, true);
		OnEquipmentInvalidated.Broadcast();
		ItemCounts = Data ? Data->ItemCounts : TMap<FRPGId, int32>();
		ItemInstances = Data ? Data->ItemInstances : TMap<FGuid, FItemInstanceData>();
		OnInventoryRestored.Broadcast();
		OnInventoryViewChanged.Broadcast();
	}
	LoadCompleted.Broadcast();
}

void UInventorySubsystem::Deinitialize()
{
	bDeinitialized = true;
	++StateRevision;
	ItemCounts.Reset();
	ItemInstances.Reset();
	++EquipmentRevision;
	EquipmentAssets.Reset();
	ABaseCharacter::OnCharacterReady.Remove(EquipmentCharacterReadyHandle);
	if (UCharacterSubsystem* Characters = GetEquipmentCharacters())
	{
		Characters->OnCharacterDataRestored.Remove(EquipmentCharactersRestoredHandle);
	}
	if (USaveGameSubsystem* Save = GetGameInstance()->GetSubsystem<USaveGameSubsystem>())
	{
		Save->OnSaveGameLoadCompleted.Remove(EquipmentSaveReadyHandle);
	}
	Super::Deinitialize();
}
