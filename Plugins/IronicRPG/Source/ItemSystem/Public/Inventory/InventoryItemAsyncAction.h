// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "Kismet/BlueprintAsyncActionBase.h"
#include "Inventory/InventorySubsystem.h"
#include "InventoryItemAsyncAction.generated.h"

UENUM(BlueprintType)
enum class EInventoryOperation : uint8 { Add, Remove, Use };
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FInventoryOperationCompleted, const FInventoryResult&, Result);

UCLASS(meta=(ExposedAsyncProxy="AsyncAction"))
class ITEMSYSTEM_API UInventoryItemAsyncAction : public UBlueprintAsyncActionBase
{
	GENERATED_BODY()
public:
	UFUNCTION(BlueprintCallable, Category="Inventory", meta=(BlueprintInternalUseOnly="true", AutoCreateRefTerm="Context"))
	static UInventoryItemAsyncAction* RequestItemOperation(UInventorySubsystem* Inventory, EInventoryOperation Operation,
		UPARAM(meta=(IdType="Item")) FRPGId ItemId, int32 Quantity, const FItemUseContext& Context);
	UFUNCTION(BlueprintCallable, Category="Inventory", meta=(BlueprintInternalUseOnly="true"))
	static UInventoryItemAsyncAction* RequestGrantLoot(UInventorySubsystem* Inventory, const FLootData& Loot);

	UFUNCTION(BlueprintCallable, Category="Inventory", meta=(BlueprintInternalUseOnly="true"))
	static UInventoryItemAsyncAction* RequestUseItemInstance(UInventorySubsystem* Inventory, FGuid InstanceId, const FItemUseContext& Context);

	virtual void Activate() override;
	UFUNCTION(BlueprintCallable, Category="Inventory")
	void Cancel();
public:
	UPROPERTY(BlueprintAssignable)
	FInventoryOperationCompleted Completed;
private:
	void Finish(FInventoryResult Result);
private:
	UPROPERTY(Transient)
	TObjectPtr<UInventorySubsystem> Inventory;
	UPROPERTY(Transient)
	FItemUseContext Context;
	UPROPERTY(Transient)
	FLootData Loot;
	FGuid InstanceId;
	bool bGrantLoot = false;
	bool bUseInstance = false;
	FRPGId ItemId;
	EInventoryOperation Operation = EInventoryOperation::Add;
	int32 Quantity = 1;
	uint64 Revision = 0;
	bool bFinished = false;
	bool bActivated = false;
	bool bCommitting = false;
};
