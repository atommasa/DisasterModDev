// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintAsyncActionBase.h"
#include "Inventory/InventoryItemAsyncAction.h"
#include "EquipmentAsyncAction.generated.h"

UCLASS(meta=(ExposedAsyncProxy="AsyncAction"))
class ITEMSYSTEM_API UEquipmentAsyncAction : public UBlueprintAsyncActionBase
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category="Equipment", meta=(BlueprintInternalUseOnly="true"))
	static UEquipmentAsyncAction* RequestEquipItem(UInventorySubsystem* Inventory,
		UPARAM(meta=(IdType="Character")) FRPGId CharacterId, FGameplayTag Slot, UPARAM(meta=(IdType="Item")) FRPGId ItemId,
		APlayerController* RequestingPlayer = nullptr);

	virtual void Activate() override;

	UFUNCTION(BlueprintCallable, Category="Equipment")
	void Cancel();

public:
	UPROPERTY(BlueprintAssignable)
	FInventoryOperationCompleted Completed;

private:
	void Finish(FInventoryResult Result);
	bool CanEditEquipment();

private:
	UPROPERTY(Transient)
	TObjectPtr<UInventorySubsystem> Inventory;

	TOptional<TWeakObjectPtr<APlayerController>> PlayerRequest;
	FRPGId CharacterId;
	FRPGId ItemId;
	FGameplayTag Slot;
	uint64 Revision = 0;
	bool bFinished = false;
	bool bActivated = false;
	bool bCommitting = false;
};
