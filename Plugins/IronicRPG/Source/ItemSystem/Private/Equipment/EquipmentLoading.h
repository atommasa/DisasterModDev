// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "Assets/RPGAssetLibrary.h"
#include "Items/ItemAsset.h"
#include "Engine/AssetManager.h"
#include "Engine/StaticMesh.h"
#include "UObject/StrongObjectPtr.h"

namespace EquipmentLoading
{
	inline void Load(const TArray<FRPGId>& Ids, TFunction<void(TArray<UObject*>)> Completion)
	{
		URPGAssetLibrary::LoadAssetArrayByRPGIdsAsync(Ids, {},
			[Completion = MoveTemp(Completion)](TArray<URPGPrimaryAsset*> Definitions) mutable
			{
				auto Retained = MakeShared<TArray<TStrongObjectPtr<UObject>>>();
				TArray<FSoftObjectPath> Paths;
				for (URPGPrimaryAsset* Definition : Definitions)
				{
					Retained->Emplace(Definition);
					const UItemAsset* Item = Cast<UItemAsset>(Definition);
					const auto* Visual = Item ? Cast<UItemFragment_WorldVisual>(
						Item->FindFragmentByClass(UItemFragment_WorldVisual::StaticClass())) : nullptr;
					if (Visual && !Visual->Mesh.IsNull()) { Paths.AddUnique(Visual->Mesh.ToSoftObjectPath()); }
				}
				auto Finished = MakeShared<bool>(false);
				auto Finish = MakeShared<TFunction<void()>>([Retained, Finished, Completion = MoveTemp(Completion)]()
				{
					if (*Finished) { return; }
					*Finished = true;
					TArray<UObject*> Assets;
					for (const auto& Object : *Retained) { Assets.Add(Object.Get()); }
					Completion(MoveTemp(Assets));
				});
				if (Paths.IsEmpty()) { (*Finish)(); return; }
				bool bLoaded = true;
				for (const auto& Path : Paths) { bLoaded &= Path.ResolveObject() != nullptr; }
				if (bLoaded) { (*Finish)(); return; }
				const auto Handle = UAssetManager::GetStreamableManager().RequestAsyncLoad(Paths,
					FStreamableDelegate::CreateLambda([Finish]() { (*Finish)(); }));
				if (!Handle) { (*Finish)(); }
			});
	}

	inline bool ValidateItem(const UItemAsset* Item, FGameplayTag Slot, FString& Error)
	{
		if (!Item) { Error = TEXT("Item definition could not be loaded."); return false; }
		if (Item->IsInstanced()) { Error = TEXT("Instanced equipment is not supported by counted slots."); return false; }
		if (!Item->ValidateDefinition(Error)) { return false; }
		const auto* Equippable = Cast<UItemFragment_Equippable>(Item->FindFragmentByClass(UItemFragment_Equippable::StaticClass()));
		if (!Equippable || !Equippable->AllowedSlots.HasTagExact(Slot))
		{
			Error = TEXT("Item is not allowed in this equipment slot."); return false;
		}
		const auto* Visual = Cast<UItemFragment_WorldVisual>(Item->FindFragmentByClass(UItemFragment_WorldVisual::StaticClass()));
		if (Visual && !Visual->Mesh.IsNull() && !Visual->Mesh.Get())
		{
			Error = TEXT("Equipment mesh could not be loaded."); return false;
		}
		return true;
	}
}
