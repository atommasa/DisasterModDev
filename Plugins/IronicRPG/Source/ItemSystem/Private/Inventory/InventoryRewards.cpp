// Copyright Ironic Studio. All Rights Reserved.

#include "Inventory/InventorySubsystem.h"
#include "Assets/RPGAssetLibrary.h"
#include "CharacterSubsystem.h"
#include "UObject/StrongObjectPtr.h"

bool UInventorySubsystem::GrantRewards(const FGameplayRewards& Rewards, FString& Diagnostic)
{
	Diagnostic.Reset();
	if (Rewards.IsEmpty()) { return true; }
	if (!IsReady())
	{
		Diagnostic = TEXT("Inventory is busy or not ready.");
		return false;
	}

	const uint64 Revision = GetStateRevision();
	const TWeakObjectPtr<UWorld> World = GetWorld();
	TArray<TStrongObjectPtr<UItemAsset>> LoadedItems;
	for (const FItemReward& Reward : Rewards.Items)
	{
		if (!Reward.ItemId.IsValid() || Reward.ItemId.GetRebuiltIdType() != UItemAsset::GetAssetTypeStatic() || Reward.Quantity <= 0)
		{
			Diagnostic = TEXT("Item rewards require an Item RPGId and a positive quantity.");
			return false;
		}
		auto* Item = Cast<UItemAsset>(URPGAssetLibrary::LoadAssetByRPGId(Reward.ItemId));
		FLootData Entry;
		Entry.ItemId = Reward.ItemId;
		Entry.Amount = Reward.Quantity;
		if (!Entry.ValidateItem(Item, Diagnostic))
		{
			Diagnostic = FString::Printf(TEXT("Item %s: %s"), *Reward.ItemId.ToString(), *Diagnostic);
			return false;
		}
		LoadedItems.Emplace(Item);
	}
	if (!IsReady() || Revision != GetStateRevision() || World.Get() != GetWorld())
	{
		Diagnostic = TEXT("Inventory changed while loading reward definitions.");
		return false;
	}

	struct FItemCountChange
	{
		int32 OldCount = 0;
		int32 NewCount = 0;
	};

	TMap<FRPGId, FItemCountChange> Counts;
	TMap<FGuid, FItemInstanceData> Instances;
	for (int32 Index = 0; Index < LoadedItems.Num(); ++Index)
	{
		const FItemReward& Reward = Rewards.Items[Index];
		const int32 OwnedCount = GetItemCount(Reward.ItemId);
		if (LoadedItems[Index]->IsInstanced())
		{
			if (OwnedCount > 0)
			{
				Diagnostic = FString::Printf(TEXT("Item %s has legacy counted stock."), *Reward.ItemId.ToString());
				return false;
			}
			FGuid InstanceId;
			do { InstanceId = FGuid::NewGuid(); } while (ItemInstances.Contains(InstanceId) || Instances.Contains(InstanceId));
			FItemInstanceData& Instance = Instances.Add(InstanceId);
			Instance.InstanceId = InstanceId;
			Instance.ItemId = Reward.ItemId;
			continue;
		}
		for (const auto& Pair : ItemInstances)
		{
			if (Pair.Value.ItemId == Reward.ItemId)
			{
				Diagnostic = FString::Printf(TEXT("Existing instances of %s must be migrated before granting counted stock."), *Reward.ItemId.ToString());
				return false;
			}
		}
		auto& Change = Counts.FindOrAdd(Reward.ItemId, FItemCountChange{OwnedCount, OwnedCount});
		if (Reward.Quantity > MAX_int32 - Change.NewCount)
		{
			Diagnostic = FString::Printf(TEXT("Item count would overflow for %s."), *Reward.ItemId.ToString());
			return false;
		}
		Change.NewCount += Reward.Quantity;
	}

	TGuardValue<bool> Guard(bMutating, true);
	for (const auto& Pair : Counts) { ItemCounts.Add(Pair.Key, Pair.Value.NewCount); }
	for (const auto& Pair : Instances) { ItemInstances.Add(Pair.Key, Pair.Value); }

	if (!Rewards.CharacterExperience.IsEmpty())
	{
		UCharacterSubsystem* Characters = GetEquipmentCharacters();
		if (!Characters) { Diagnostic = TEXT("The character subsystem is unavailable."); }
		if (!Characters || !Characters->GrantExperienceRewards(Rewards.CharacterExperience, Diagnostic))
		{
			for (const auto& Pair : Counts)
			{
				if (Pair.Value.OldCount > 0) { ItemCounts.Add(Pair.Key, Pair.Value.OldCount); }
				else { ItemCounts.Remove(Pair.Key); }
			}
			for (const auto& Pair : Instances) { ItemInstances.Remove(Pair.Key); }
			return false;
		}
	}

	// All reward state is committed before inventory observers run.
	for (const auto& Pair : Counts)
	{
		OnItemCountChanged.Broadcast(Pair.Key, Pair.Value.OldCount, Pair.Value.NewCount, EInventoryChangeReason::Acquired);
	}
	for (const auto& Pair : Instances) { OnItemInstanceChanged.Broadcast(Pair.Value, EInventoryChangeReason::Acquired); }
	if (!Counts.IsEmpty() || !Instances.IsEmpty()) { OnInventoryViewChanged.Broadcast(); }
	return true;
}
