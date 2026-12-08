// Copyright Ironic Studio. All Rights Reserved.

#include "UI/ItemListModel.h"

#include "Assets/RPGAssetLibrary.h"
#include "Engine/Texture2D.h"
#include "Items/ItemAsset.h"

void UItemListEntry::Update(const FItemListRecord& Record, const UItemAsset* Definition, int32 DisplayQuantity)
{
	const FText Name = Definition && !Definition->GetDisplayName().IsEmpty()
		? Definition->GetDisplayName() : FText::FromName(Record.ItemId.Id);
	const FText Details = Definition ? Definition->GetDescription() : FText::GetEmpty();
	UTexture2D* Texture = Definition ? Definition->Icon.Get() : nullptr;
	const FGameplayTagContainer Tags = Definition ? Definition->CategoryTags : FGameplayTagContainer();
	const bool bNewStackable = Definition && Definition->IsStackable() && !Record.InstanceId.IsValid();
	const bool bMatchingStorage = Definition && (Definition->IsInstanced() == Record.InstanceId.IsValid());
	const auto* Use = Definition ? Cast<UItemFragment_Use>(Definition->FindFragmentByClass(UItemFragment_Use::StaticClass())) : nullptr;
	const bool bNewCanUse = bMatchingStorage && Use && Use->ActionClass && Record.AvailableQuantity > 0;
	const bool bChanged = ItemId != Record.ItemId || InstanceId != Record.InstanceId || InteractionTag != Record.InteractionTag
		|| !DisplayName.EqualTo(Name) || !Description.EqualTo(Details) || Icon != Texture || CategoryTags != Tags
		|| Quantity != DisplayQuantity || AvailableQuantity != Record.AvailableQuantity || bStackable != bNewStackable || bCanUse != bNewCanUse;
	if (!bChanged)
	{
		return;
	}

	ItemId = Record.ItemId;
	InstanceId = Record.InstanceId;
	InteractionTag = Record.InteractionTag;
	DisplayName = Name;
	Description = Details;
	Icon = Texture;
	CategoryTags = Tags;
	Quantity = DisplayQuantity;
	AvailableQuantity = Record.AvailableQuantity;
	bStackable = bNewStackable;
	bCanUse = bNewCanUse;
	OnChanged.Broadcast();
}

void UItemListModel::SetRecords(TArray<FItemListRecord> InRecords)
{
	Records = MoveTemp(InRecords);
	TArray<FRPGId> PendingIds;
	for (const FItemListRecord& Record : Records)
	{
		if (!Record.ItemId.IsValid() || Record.Quantity <= 0 || RequestedIds.Contains(Record.ItemId))
		{
			continue;
		}

		RequestedIds.Add(Record.ItemId);
		if (UItemAsset* Definition = URPGAssetLibrary::GetRPGAsset<UItemAsset>(Record.ItemId))
		{
			Definitions.Add(Record.ItemId, Definition);
		}
		else if (UAssetManager::Get().GetPrimaryAssetPath(Record.ItemId.ToPrimaryAssetId()).IsValid())
		{
			PendingIds.Add(Record.ItemId);
		}
	}

	const uint64 RequestGeneration = Generation;
	if (!PendingIds.IsEmpty())
	{
		++PendingDefinitionRequests;
	}
	RebuildEntries();
	if (PendingIds.IsEmpty() || RequestGeneration != Generation)
	{
		return;
	}

	const TWeakObjectPtr<UItemListModel> WeakModel(this);
	URPGAssetLibrary::LoadAssetArrayByRPGIdsAsync(PendingIds, {}, [WeakModel, RequestGeneration](TArray<URPGPrimaryAsset*> Loaded)
	{
		UItemListModel* Model = WeakModel.Get();
		if (!Model || Model->Generation != RequestGeneration)
		{
			return;
		}

		--Model->PendingDefinitionRequests;
		for (URPGPrimaryAsset* Asset : Loaded)
		{
			if (UItemAsset* Definition = Cast<UItemAsset>(Asset))
			{
				Model->Definitions.Add(Definition->GetId(), Definition);
			}
		}
		Model->RebuildEntries();
	});
}

void UItemListModel::Reset()
{
	++Generation;
	Records.Reset();
	Entries.Reset();
	Definitions.Reset();
	RequestedIds.Reset();
	PendingDefinitionRequests = 0;
}

UItemAsset* UItemListModel::FindDefinition(FRPGId ItemId) const
{
	return Definitions.FindRef(ItemId);
}

void UItemListModel::RebuildEntries()
{
	TMap<FItemListEntryKey, UItemListEntry*> Existing;
	for (UItemListEntry* Entry : Entries)
	{
		Existing.Add(Entry->GetKey(), Entry);
	}

	TArray<TObjectPtr<UItemListEntry>> Updated;
	for (const FItemListRecord& Record : Records)
	{
		if (!Record.ItemId.IsValid() || Record.Quantity <= 0)
		{
			continue;
		}

		const UItemAsset* Definition = Definitions.FindRef(Record.ItemId);
		const bool bInstance = Record.InstanceId.IsValid();
		const bool bSplit = Definition && !Definition->IsInstanced() && !Definition->IsStackable() && !bInstance;
		const int32 EntryCount = bSplit ? Record.Quantity : 1;
		for (int32 Index = 0; Index < EntryCount; ++Index)
		{
			const FItemListEntryKey Key{Record.ItemId, Record.InstanceId, Record.SourceId, bSplit ? Index : INDEX_NONE};
			UItemListEntry* Entry = Existing.FindRef(Key);
			if (!Entry)
			{
				Entry = NewObject<UItemListEntry>(this);
				Entry->Key = Key;
			}
			Entry->Update(Record, Definition, bInstance || bSplit ? 1 : Record.Quantity);
			Updated.Add(Entry);
		}
	}

	Entries = MoveTemp(Updated);
	OnEntriesUpdated.Broadcast();
}
