// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/RPGGameInstanceSubsystem.h"
#include "Items/ItemAsset.h"
#include "Items/EquipmentTypes.h"
#include "Items/LootTable.h"
#include "Rewards/GameplayRewards.h"
#include "SaveGame/Saveable.h"
#include "InventorySubsystem.generated.h"

UENUM(BlueprintType)
enum class EInventoryResult : uint8
{
	Success,
	Failed,
	Cancelled
};

USTRUCT(BlueprintType)
struct ITEMSYSTEM_API FInventoryResult
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadOnly, Category="Inventory")
	EInventoryResult Code = EInventoryResult::Success;

	UPROPERTY(BlueprintReadOnly, Category="Inventory")
	FString Diagnostic;

	UPROPERTY(BlueprintReadOnly, Category="Inventory")
	int32 QuantityChanged = 0;

	UPROPERTY(BlueprintReadOnly, Category="Inventory")
	FGuid InstanceId;

	bool IsSuccess() const { return Code == EInventoryResult::Success; }

	static FInventoryResult Make(EInventoryResult Code, const FString& Diagnostic = FString(), int32 Delta = 0);
};

UENUM(BlueprintType)
enum class EInventoryChangeReason : uint8
{
	Acquired,
	Removed,
	Used
};

USTRUCT()
struct ITEMSYSTEM_API FInventorySaveData
{
	GENERATED_BODY()

public:
	UPROPERTY(SaveGame)
	int32 SchemaVersion = 1;

	UPROPERTY(SaveGame)
	TMap<FRPGId, int32> ItemCounts;

	UPROPERTY(SaveGame)
	TMap<FGuid, FItemInstanceData> ItemInstances;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FInventoryCountChanged, FRPGId, ItemId, int32, OldCount, int32, NewCount, EInventoryChangeReason, Reason);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FInventoryItemUsed, FRPGId, ItemId, const FItemUseContext&, Context);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FInventoryInstanceChanged, const FItemInstanceData&, Instance, EInventoryChangeReason, Reason);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FInventoryRestored);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FInventoryViewChanged);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FCharacterEquipmentChanged, FRPGId, CharacterId, FGameplayTag, Slot);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEquipmentPrepared, const FInventoryResult&, Result);

class UCharacterSubsystem;
class ABaseCharacter;

UCLASS(BlueprintType, Blueprintable)
class ITEMSYSTEM_API UInventorySubsystem : public URPGGameInstanceSubsystem, public ISaveable, public IGameplayRewardReceiver
{
	GENERATED_BODY()

public:
	virtual bool GrantRewards(const FGameplayRewards& Rewards, FString& Diagnostic) override;

	// Grant a resolved loot entry after the caller has selected its reward.
	UFUNCTION(BlueprintCallable, Category="Inventory")
	FInventoryResult GrantLoot(const FLootData& Loot, FItemInstanceData& GrantedInstance);

	UFUNCTION(BlueprintCallable, Category="Inventory")
	FInventoryResult CreateLootInstance(const FLootData& Loot, FItemInstanceData& Instance) const;

	UFUNCTION(BlueprintCallable, Category="Inventory")
	FInventoryResult ReceiveItemInstance(const FItemInstanceData& Instance);

	UFUNCTION(BlueprintCallable, Category="Inventory")
	FInventoryResult RemoveItemInstance(FGuid InstanceId);

	UFUNCTION(BlueprintCallable, Category="Inventory")
	FInventoryResult UseItemInstance(FGuid InstanceId, const FItemUseContext& Context);

	UFUNCTION(BlueprintPure, Category="Inventory")
	bool GetItemInstance(FGuid InstanceId, FItemInstanceData& Instance) const;

	UFUNCTION(BlueprintPure, Category="Inventory")
	TArray<FItemInstanceData> GetItemInstances() const;

	UFUNCTION(BlueprintPure, Category="Inventory")
	TArray<FItemInstanceData> FindMatchingItemInstances(const FItemInteractionRequirement& Requirement) const;

	bool HasMatchingItemInstance(const FItemInteractionRequirement& Requirement) const;

	// Add/use require a loaded definition; use Request Item Operation for cold assets.
	UFUNCTION(BlueprintCallable, Category="Inventory", meta=(IdType="Item"))
	FInventoryResult AddItem(UPARAM(meta=(IdType="Item")) FRPGId ItemId, int32 Quantity = 1);

	UFUNCTION(BlueprintCallable, Category="Inventory", meta=(IdType="Item"))
	FInventoryResult RemoveItem(UPARAM(meta=(IdType="Item")) FRPGId ItemId, int32 Quantity = 1);

	UFUNCTION(BlueprintCallable, Category="Inventory", meta=(IdType="Item"))
	FInventoryResult UseItem(UPARAM(meta=(IdType="Item")) FRPGId ItemId, const FItemUseContext& Context);

	UFUNCTION(BlueprintPure, Category="Inventory", meta=(IdType="Item"))
	int32 GetItemCount(UPARAM(meta=(IdType="Item")) FRPGId ItemId) const;

	UFUNCTION(BlueprintPure, Category="Inventory", meta=(IdType="Item"))
	int32 GetAvailableItemCount(UPARAM(meta=(IdType="Item")) FRPGId ItemId) const;

	UFUNCTION(BlueprintCallable, Category="Equipment")
	FInventoryResult EquipItem(UPARAM(meta=(IdType="Character")) FRPGId CharacterId, FGameplayTag Slot, UPARAM(meta=(IdType="Item")) FRPGId ItemId);

	UFUNCTION(BlueprintCallable, Category="Equipment")
	FInventoryResult UnequipItem(UPARAM(meta=(IdType="Character")) FRPGId CharacterId, FGameplayTag Slot);

	UFUNCTION(BlueprintPure, Category="Equipment")
	FEquipmentSaveData GetCharacterEquipment(UPARAM(meta=(IdType="Character")) FRPGId CharacterId) const;

	UFUNCTION(BlueprintPure, Category="Equipment")
	TMap<FRPGId, FEquipmentInventoryEntry> GetEquipmentInventorySnapshot() const;

	UFUNCTION(BlueprintCallable, Category="Equipment")
	void PrepareEquipment();

	UFUNCTION(BlueprintPure, Category="Equipment")
	bool IsEquipmentReady() const;

	UFUNCTION(BlueprintPure, Category="Inventory")
	TMap<FRPGId, int32> GetInventorySnapshot() const { return ItemCounts; }

	UFUNCTION(BlueprintPure, Category="Inventory")
	TMap<FRPGId, int32> GetAvailableInventorySnapshot() const;

	/** Uses the referenced item and exposes the operation result for UI. */
	UFUNCTION(BlueprintCallable, Category="Inventory")
	bool UseItemReference(FRPGId ItemId, FGuid InstanceId, const FItemUseContext& Context, FString& Diagnostic);

	UFUNCTION(BlueprintPure, Category="Inventory")
	bool IsReady() const;

	uint64 GetStateRevision() const { return StateRevision; }
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual FName GetSaveModuleType() const override;
	virtual void SaveDataTo(FInstancedStruct& SaveData) override;
	virtual void LoadDataFrom(const FInstancedStruct& SaveData) override;
	virtual FSimpleMulticastDelegate& OnLoadComplete() override { return LoadCompleted; }

public:
	FSimpleMulticastDelegate OnEquipmentInvalidated;

	UPROPERTY(BlueprintAssignable, Category="Inventory")
	FInventoryCountChanged OnItemCountChanged;

	UPROPERTY(BlueprintAssignable, Category="Inventory")
	FInventoryItemUsed OnItemUsed;

	UPROPERTY(BlueprintAssignable, Category="Inventory")
	FInventoryInstanceChanged OnItemInstanceChanged;

	UPROPERTY(BlueprintAssignable, Category="Inventory")
	FInventoryRestored OnInventoryRestored;

	/** Invalidates owned, available, and instance snapshots for presentation readers. */
	UPROPERTY(BlueprintAssignable, Category="Inventory")
	FInventoryViewChanged OnInventoryViewChanged;

	UPROPERTY(BlueprintAssignable, Category="Equipment")
	FCharacterEquipmentChanged OnEquipmentChanged;

	UPROPERTY(BlueprintAssignable, Category="Equipment")
	FEquipmentPrepared OnEquipmentPrepared;

private:
	FInventoryResult CheckOperation(FRPGId ItemId) const;
	FInventoryResult ExecuteItemUse(FRPGId ItemId, FItemUseContext Context);
	void CommitCount(FRPGId ItemId, int32 NewCount, EInventoryChangeReason Reason);
	void HandleEquipmentCharacterReady(ABaseCharacter* Character);
	void HandleEquipmentCharactersRestored();
	void FinishEquipmentPreparation(uint64 Revision, const TMap<FRPGId, FEquipmentSaveData>& Snapshot, TArray<UObject*> Assets);
	UCharacterSubsystem* GetEquipmentCharacters() const;

private:
	UPROPERTY(Transient)
	TMap<FRPGId, int32> ItemCounts;

	UPROPERTY(Transient)
	TMap<FGuid, FItemInstanceData> ItemInstances;

	FSimpleMulticastDelegate LoadCompleted;

	uint64 StateRevision = 0;

	bool bMutating = false;
	bool bLoadFailed = false;
	bool bDeinitialized = false;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UObject>> EquipmentAssets;

	uint64 EquipmentRevision = 0;
	bool bEquipmentLoading = false;
	bool bEquipmentInvalid = false;
	FDelegateHandle EquipmentSaveReadyHandle;
	FDelegateHandle EquipmentCharacterReadyHandle;
	FDelegateHandle EquipmentCharactersRestoredHandle;
};
