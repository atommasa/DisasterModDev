// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "DataTypes/RPGId.h"
#include "GameplayTagContainer.h"
#include "ItemListModel.generated.h"

class UItemAsset;
class UTexture2D;

USTRUCT(BlueprintType)
struct RPGGAMEPLAY_API FItemListRecord
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Item")
	FRPGId ItemId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Item")
	FGuid InstanceId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Item")
	FGameplayTag InteractionTag;

	// Optional identity for sources with multiple records of the same definition.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Item")
	FName SourceId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Item")
	int32 Quantity = 1;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Item")
	int32 AvailableQuantity = 1;
};

USTRUCT()
struct FItemListEntryKey
{
	GENERATED_BODY()

	UPROPERTY()
	FRPGId ItemId;

	UPROPERTY()
	FGuid InstanceId;

	UPROPERTY()
	FName SourceId;

	UPROPERTY()
	int32 DisplayIndex = INDEX_NONE;

	bool operator==(const FItemListEntryKey&) const = default;

	friend uint32 GetTypeHash(const FItemListEntryKey& Key)
	{
		return HashCombineFast(HashCombineFast(GetTypeHash(Key.ItemId), GetTypeHash(Key.InstanceId)),
			HashCombineFast(GetTypeHash(Key.SourceId), GetTypeHash(Key.DisplayIndex)));
	}
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FItemListEntryChanged);

/** One item object supplied to a ListView or TileView. */
UCLASS(BlueprintType)
class RPGGAMEPLAY_API UItemListEntry : public UObject
{
	GENERATED_BODY()

public:
	const FItemListEntryKey& GetKey() const { return Key; }

public:
	UPROPERTY(BlueprintReadOnly, Category="Item")
	FRPGId ItemId;

	UPROPERTY(BlueprintReadOnly, Category="Item")
	FGuid InstanceId;

	UPROPERTY(BlueprintReadOnly, Category="Item")
	FGameplayTag InteractionTag;

	UPROPERTY(BlueprintReadOnly, Category="Item")
	FText DisplayName;

	UPROPERTY(BlueprintReadOnly, Category="Item")
	FText Description;

	UPROPERTY(BlueprintReadOnly, Category="Item")
	TObjectPtr<UTexture2D> Icon;

	UPROPERTY(BlueprintReadOnly, Category="Item")
	FGameplayTagContainer CategoryTags;

	UPROPERTY(BlueprintReadOnly, Category="Item")
	int32 Quantity = 0;

	UPROPERTY(BlueprintReadOnly, Category="Item")
	int32 AvailableQuantity = 0;

	UPROPERTY(BlueprintReadOnly, Category="Item")
	bool bStackable = false;

	UPROPERTY(BlueprintReadOnly, Category="Item")
	bool bCanUse = false;

	UPROPERTY(BlueprintAssignable, Category="Item")
	FItemListEntryChanged OnChanged;

private:
	friend class UItemListModel;
	void Update(const FItemListRecord& Record, const UItemAsset* Definition, int32 DisplayQuantity);

private:
	FItemListEntryKey Key;
};

/** Resolves item definitions and maintains stable list objects for one presentation. */
UCLASS(BlueprintType)
class RPGGAMEPLAY_API UItemListModel : public UObject
{
	GENERATED_BODY()

public:
	void SetRecords(TArray<FItemListRecord> InRecords);
	void Reset();
	const TArray<TObjectPtr<UItemListEntry>>& GetEntries() const { return Entries; }
	UItemAsset* FindDefinition(FRPGId ItemId) const;
	bool HasPendingDefinitions() const { return PendingDefinitionRequests > 0; }

public:
	FSimpleMulticastDelegate OnEntriesUpdated;

private:
	void RebuildEntries();

private:
	UPROPERTY(Transient)
	TArray<TObjectPtr<UItemListEntry>> Entries;

	UPROPERTY(Transient)
	TMap<FRPGId, TObjectPtr<UItemAsset>> Definitions;

	TArray<FItemListRecord> Records;
	TSet<FRPGId> RequestedIds;
	int32 PendingDefinitionRequests = 0;
	uint64 Generation = 0;
};
