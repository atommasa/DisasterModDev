// Copyright Ironic Studio. All Rights Reserved.
#include "Inventory/InventorySubsystem.h"
#include "Equipment/EquipmentLoading.h"
#include "CharacterSubsystem.h"
#include "Characters/BaseCharacter.h"
#include "Characters/CharacterAsset.h"
#include "SaveGameSubsystem.h"
#include "Engine/GameInstance.h"
#include "Equipment/EquipmentComponent.h"
#include "Components/SkeletalMeshComponent.h"

UCharacterSubsystem* UInventorySubsystem::GetEquipmentCharacters() const
{
	return GetGameInstance() ? GetGameInstance()->GetSubsystem<UCharacterSubsystem>() : nullptr;
}

bool UInventorySubsystem::IsEquipmentReady() const
{
	if (bEquipmentLoading || bEquipmentInvalid || bLoadFailed || bDeinitialized) { return false; }
	const USaveGameSubsystem* Save = GetGameInstance() ? GetGameInstance()->GetSubsystem<USaveGameSubsystem>() : nullptr;
	return !Save || Save->PendingSubsystems.IsEmpty();
}

void UInventorySubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UCharacterSubsystem>();
	Collection.InitializeDependency<USaveGameSubsystem>();
	if (UCharacterSubsystem* Characters = GetEquipmentCharacters())
	{
		EquipmentCharactersRestoredHandle = Characters->OnCharacterDataRestored.AddUObject(
			this, &UInventorySubsystem::HandleEquipmentCharactersRestored);
	}
	if (USaveGameSubsystem* Save = GetGameInstance()->GetSubsystem<USaveGameSubsystem>())
	{
		EquipmentSaveReadyHandle = Save->OnSaveGameLoadCompleted.AddUObject(this, &UInventorySubsystem::PrepareEquipment);
	}
	EquipmentCharacterReadyHandle = ABaseCharacter::OnCharacterReady.AddUObject(this, &UInventorySubsystem::HandleEquipmentCharacterReady);
}

void UInventorySubsystem::HandleEquipmentCharacterReady(ABaseCharacter* Character)
{
	if (Character && Character->GetGameInstance() == GetGameInstance() && Character->UsesCharacterDataMap()) { PrepareEquipment(); }
}

void UInventorySubsystem::HandleEquipmentCharactersRestored()
{
	++EquipmentRevision;
	bEquipmentInvalid = true;
	OnEquipmentInvalidated.Broadcast();
	PrepareEquipment();
}

int32 UInventorySubsystem::GetAvailableItemCount(FRPGId ItemId) const
{
	int64 Occupied = 0;
	if (const UCharacterSubsystem* Characters = GetEquipmentCharacters())
	{
		for (const auto& Character : Characters->CharacterDataMap)
		{
			for (const auto& Slot : Character.Value.Equipment.Slots) { Occupied += Slot.Value == ItemId ? 1 : 0; }
		}
	}
	return static_cast<int32>(FMath::Max<int64>(0, static_cast<int64>(GetItemCount(ItemId)) - Occupied));
}

FEquipmentSaveData UInventorySubsystem::GetCharacterEquipment(FRPGId CharacterId) const
{
	const UCharacterSubsystem* Characters = GetEquipmentCharacters();
	const FCharacterSaveData* Data = Characters ? Characters->CharacterDataMap.Find(CharacterId) : nullptr;
	return Data ? Data->Equipment : FEquipmentSaveData();
}

TMap<FRPGId, FEquipmentInventoryEntry> UInventorySubsystem::GetEquipmentInventorySnapshot() const
{
	TMap<FRPGId, FEquipmentInventoryEntry> Snapshot;
	Snapshot.Reserve(ItemCounts.Num());
	for (const TPair<FRPGId, int32>& Item : ItemCounts)
	{
		Snapshot.Add(Item.Key).AvailableQuantity = Item.Value;
	}
	if (const UCharacterSubsystem* Characters = GetEquipmentCharacters())
	{
		for (const auto& Character : Characters->CharacterDataMap)
		{
			for (const auto& Slot : Character.Value.Equipment.Slots)
			{
				if (FEquipmentInventoryEntry* Entry = Snapshot.Find(Slot.Value))
				{
					Entry->Assignments.Add({Character.Key, Slot.Key});
					Entry->AvailableQuantity = FMath::Max(0, Entry->AvailableQuantity - 1);
				}
			}
		}
	}
	return Snapshot;
}

FInventoryResult UInventorySubsystem::EquipItem(FRPGId CharacterId, FGameplayTag Slot, FRPGId ItemId)
{
	FInventoryResult Result = CheckOperation(ItemId);
	if (!Result.IsSuccess()) { return Result; }
	UCharacterSubsystem* Characters = GetEquipmentCharacters();
	const FCharacterSaveData* Data = Characters ? Characters->CharacterDataMap.Find(CharacterId) : nullptr;
	const UCharacterAsset* Definition = URPGAssetLibrary::GetRPGAsset<UCharacterAsset>(CharacterId);
	const UItemAsset* Item = URPGAssetLibrary::GetRPGAsset<UItemAsset>(ItemId);
	const FEquipmentSlotDefinition* SlotDefinition = Definition ? Definition->FindEquipmentSlot(Slot) : nullptr;
	FString Error;
	if (!Data || !SlotDefinition || !Definition->ValidateEquipmentDefinitions(Error))
	{
		return FInventoryResult::Make(EInventoryResult::Failed, TEXT("Character or equipment slot is invalid or not loaded."));
	}
	if (!EquipmentLoading::ValidateItem(Item, *SlotDefinition, Error)) { return FInventoryResult::Make(EInventoryResult::Failed, Error); }
	if (Data->Equipment.bPendingInitialGrant)
	{
		return FInventoryResult::Make(EInventoryResult::Failed, TEXT("Prepare initial equipment before changing slots."));
	}
	TArray<UEquipmentComponent*> Components;
	for (ABaseCharacter* Character : Characters->FindCharactersById(CharacterId))
	{
		if (!Character->UsesCharacterDataMap()) { continue; }
		if (auto* Component = Character->FindComponentByClass<UEquipmentComponent>())
		{
			if (!Component->ValidateItemAttributes(Item, Error)) { return FInventoryResult::Make(EInventoryResult::Failed, Error); }
			Components.Add(Component);
		}
	}
	const auto* Visual = Cast<UItemFragment_WorldVisual>(Item->FindFragmentByClass(UItemFragment_WorldVisual::StaticClass()));
	if (Visual && Visual->Mesh.Get() && !SlotDefinition->SocketName.IsNone())
	{
		for (ABaseCharacter* Character : Characters->FindCharactersById(CharacterId))
		{
			if (Character->UsesCharacterDataMap() && Character->FindComponentByClass<UEquipmentComponent>() &&
				!Character->GetMesh()->DoesSocketExist(SlotDefinition->SocketName))
			{
				return FInventoryResult::Make(EInventoryResult::Failed, TEXT("Equipment attachment socket does not exist."));
			}
		}
	}
	if (Data->Equipment.Slots.FindRef(Slot) == ItemId) { return FInventoryResult(); }
	if (GetAvailableItemCount(ItemId) < 1)
	{
		return FInventoryResult::Make(EInventoryResult::Failed, TEXT("No unequipped item is available."));
	}
	const FEquipmentSaveData Previous = Data->Equipment;
	FEquipmentSaveData Equipment = Previous;
	Equipment.Slots.Add(Slot, ItemId);
	{
		TGuardValue<bool> Guard(bMutating, true);
		Characters->SetCharacterEquipment(CharacterId, Equipment);
		for (UEquipmentComponent* Component : Components)
		{
			Component->RefreshEquipment();
			if (!Component->IsEquipmentReady())
			{
				Error = Component->GetEquipmentDiagnostic();
				Characters->SetCharacterEquipment(CharacterId, Previous);
				for (UEquipmentComponent* Restore : Components) { Restore->RefreshEquipment(); }
				return FInventoryResult::Make(EInventoryResult::Failed,
					Error.IsEmpty() ? TEXT("Equipment component is still preparing.") : Error);
			}
		}
		OnEquipmentChanged.Broadcast(CharacterId, Slot);
		OnInventoryViewChanged.Broadcast();
	}
	return FInventoryResult();
}

FInventoryResult UInventorySubsystem::UnequipItem(FRPGId CharacterId, FGameplayTag Slot)
{
	const USaveGameSubsystem* Save = GetGameInstance() ? GetGameInstance()->GetSubsystem<USaveGameSubsystem>() : nullptr;
	if (bMutating || bEquipmentLoading || bLoadFailed || bDeinitialized || (Save && !Save->PendingSubsystems.IsEmpty()))
	{
		return FInventoryResult::Make(EInventoryResult::Failed, TEXT("Inventory is not ready."));
	}
	UCharacterSubsystem* Characters = GetEquipmentCharacters();
	const FCharacterSaveData* Data = Characters ? Characters->CharacterDataMap.Find(CharacterId) : nullptr;
	if (!Data || !Data->Equipment.Slots.Contains(Slot))
	{
		return FInventoryResult::Make(EInventoryResult::Failed, TEXT("Equipment slot is empty or character is unknown."));
	}
	if (Data->Equipment.bPendingInitialGrant)
	{
		return FInventoryResult::Make(EInventoryResult::Failed, TEXT("Prepare initial equipment before changing slots."));
	}
	FEquipmentSaveData Equipment = Data->Equipment;
	Equipment.Slots.Remove(Slot);
	{
		TGuardValue<bool> Guard(bMutating, true);
		Characters->SetCharacterEquipment(CharacterId, Equipment);
		OnEquipmentChanged.Broadcast(CharacterId, Slot);
		OnInventoryViewChanged.Broadcast();
	}
	if (bEquipmentInvalid) { PrepareEquipment(); }
	return FInventoryResult();
}

void UInventorySubsystem::PrepareEquipment()
{
	const USaveGameSubsystem* Save = GetGameInstance() ? GetGameInstance()->GetSubsystem<USaveGameSubsystem>() : nullptr;
	if (bDeinitialized || bMutating || bLoadFailed || (Save && !Save->PendingSubsystems.IsEmpty())) { return; }
	const uint64 Revision = ++EquipmentRevision;
	bEquipmentLoading = true;
	bEquipmentInvalid = false;
	TMap<FRPGId, FEquipmentSaveData> Snapshot;
	TArray<FRPGId> Ids;
	if (const UCharacterSubsystem* Characters = GetEquipmentCharacters())
	{
		for (const auto& Pair : Characters->CharacterDataMap)
		{
			Snapshot.Add(Pair.Key, Pair.Value.Equipment);
			if (Pair.Value.Equipment.Slots.IsEmpty()) { continue; }
			Ids.AddUnique(Pair.Key);
			for (const auto& Slot : Pair.Value.Equipment.Slots) { Ids.AddUnique(Slot.Value); }
		}
	}
	if (Ids.IsEmpty()) { FinishEquipmentPreparation(Revision, Snapshot, {}); return; }
	TWeakObjectPtr<UInventorySubsystem> WeakThis(this);
	EquipmentLoading::Load(Ids, [WeakThis, Revision, Snapshot](TArray<UObject*> Assets)
	{
		if (UInventorySubsystem* Inventory = WeakThis.Get())
		{
			Inventory->FinishEquipmentPreparation(Revision, Snapshot, MoveTemp(Assets));
		}
	});
}

void UInventorySubsystem::FinishEquipmentPreparation(uint64 Revision, const TMap<FRPGId, FEquipmentSaveData>& Snapshot, TArray<UObject*> Assets)
{
	if (Revision != EquipmentRevision || bDeinitialized || bLoadFailed) { return; }
	UCharacterSubsystem* Characters = GetEquipmentCharacters();
	if ((Characters && Characters->CharacterDataMap.Num() != Snapshot.Num()) || (!Characters && !Snapshot.IsEmpty())) { PrepareEquipment(); return; }
	for (const auto& Pair : Snapshot)
	{
		const FCharacterSaveData* Current = Characters ? Characters->CharacterDataMap.Find(Pair.Key) : nullptr;
		if (!Current || !(Current->Equipment == Pair.Value)) { PrepareEquipment(); return; }
	}
	TMap<FRPGId, int64> Demand;
	TMap<FRPGId, int64> Grants;
	FString Error;
	for (const auto& Pair : Snapshot)
	{
		if (Pair.Value.Slots.IsEmpty()) { continue; }
		const UCharacterAsset* Definition = URPGAssetLibrary::GetRPGAsset<UCharacterAsset>(Pair.Key);
		if (!Definition || !Definition->ValidateEquipmentDefinitions(Error))
		{
			Error = TEXT("Equipped character definition is missing or invalid."); break;
		}
		for (const auto& Slot : Pair.Value.Slots)
		{
			const FEquipmentSlotDefinition* SlotDefinition = Definition->FindEquipmentSlot(Slot.Key);
			if (!SlotDefinition)
			{
				Error = TEXT("Saved equipment references an undeclared slot."); break;
			}
			if (!EquipmentLoading::ValidateItem(URPGAssetLibrary::GetRPGAsset<UItemAsset>(Slot.Value), *SlotDefinition, Error))
			{
				Error = FString::Printf(TEXT("Character %s, slot %s, item %s. %s"),
					*Pair.Key.ToString(), *Slot.Key.ToString(), *Slot.Value.ToString(), *Error);
				break;
			}
			++Demand.FindOrAdd(Slot.Value);
			if (Pair.Value.bPendingInitialGrant) { ++Grants.FindOrAdd(Slot.Value); }
		}
		if (!Error.IsEmpty()) { break; }
	}
	if (Error.IsEmpty())
	{
		for (const auto& Pair : Demand)
		{
			const int64 Owned = static_cast<int64>(GetItemCount(Pair.Key)) + Grants.FindRef(Pair.Key);
			if (Owned < Pair.Value || Owned > MAX_int32) { Error = TEXT("Equipment ownership is insufficient or would overflow."); break; }
		}
	}
	bEquipmentLoading = false;
	bEquipmentInvalid = !Error.IsEmpty();
	if (bEquipmentInvalid)
	{
		OnEquipmentPrepared.Broadcast(FInventoryResult::Make(EInventoryResult::Failed, Error));
		return;
	}
	TGuardValue<bool> Guard(bMutating, true);
	EquipmentAssets.Reset();
	for (UObject* Asset : Assets) { EquipmentAssets.Add(Asset); }
	for (const auto& Pair : Grants) { ItemCounts.FindOrAdd(Pair.Key) += static_cast<int32>(Pair.Value); }
	for (const auto& Pair : Snapshot)
	{
		FEquipmentSaveData Equipment = Pair.Value;
		Equipment.bPendingInitialGrant = false;
		Characters->SetCharacterEquipment(Pair.Key, Equipment);
	}
	if (!Grants.IsEmpty()) { OnInventoryRestored.Broadcast(); }
	OnEquipmentPrepared.Broadcast(FInventoryResult());
	OnInventoryViewChanged.Broadcast();
}
