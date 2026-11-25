// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "Inventory/InventoryItemAsyncAction.h"
#include "InventoryTestTypes.generated.h"

// No subsystem or asset subclasses: these helpers never enter production discovery.
UCLASS()
class UInventoryTestObserver : public UObject
{
	GENERATED_BODY()
public:
	UFUNCTION()
	void CountChanged(FRPGId Id, int32 Old, int32 New, EInventoryChangeReason Reason)
	{
		++Changes;
		if (Inventory) { Reentry = Inventory->RemoveItem(Id, 1).Code; }
	}
	UFUNCTION()
	void Used(FRPGId Id, const FItemUseContext& Context) { ++Uses; }
	UFUNCTION()
	void Restored() { ++Restores; }
	UFUNCTION()
	void Completed(const FInventoryResult& InResult) { ++Completions; Result = InResult; }
public:
	UPROPERTY()
	TObjectPtr<UInventorySubsystem> Inventory;
	int32 Changes = 0;
	int32 Uses = 0;
	int32 Restores = 0;
	int32 Completions = 0;
	EInventoryResult Reentry = EInventoryResult::Success;
	FInventoryResult Result;
};

UCLASS()
class UInventoryTestUseAction : public UItemUseAction
{
	GENERATED_BODY()
public:
	virtual bool Execute_Implementation(const UItemAsset* Item, const FItemUseContext& Context) override
	{
		return !Context.Target->ActorHasTag(TEXT("RejectItemUse"));
	}
};

UCLASS(Transient)
class UInventoryTestRequirementProvider : public UActorComponent, public IItemInteractionRequirementProvider
{
	GENERATED_BODY()

public:
	virtual const FItemInteractionRequirement* GetItemInteractionRequirement() const override { return &Requirement; }

public:
	FItemInteractionRequirement Requirement;
};
