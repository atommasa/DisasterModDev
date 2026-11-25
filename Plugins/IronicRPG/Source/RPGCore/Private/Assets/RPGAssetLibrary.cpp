// Copyright Ironic Studio. All Rights Reserved.


#include "Assets/RPGAssetLibrary.h"
#include "Assets/RPGAssetMacros.h"
#include "Engine/World.h"

DEFINE_LOG_CATEGORY(LogRPGAssetLibrary);

namespace
{
	FRPGVoidCoroutine LoadAssetsForBlueprint(UObject* WorldContextObject, TArray<FRPGId> Ids, TArray<FName> Bundles,
		TSubclassOf<URPGPrimaryAsset> AssetClass, TArray<URPGPrimaryAsset*>& LoadedAssets, FLatentActionInfo LatentInfo)
	{
		const TWeakObjectPtr<UObject> CallbackTarget(LatentInfo.CallbackTarget);
		const bool bHasCallbackTarget = LatentInfo.CallbackTarget != nullptr;
		LoadedAssets.Reset();
		const auto LoadResult = co_await URPGAssetLibrary::LoadAssetArrayByRPGIdsAsync(Ids, Bundles);
		if (!LoadResult.IsSuccess() || (bHasCallbackTarget && !CallbackTarget.IsValid()))
		{
			co_return;
		}

		for (URPGPrimaryAsset* Result : LoadResult.Value)
		{
			if (Result && (!AssetClass || Result->IsA(AssetClass)))
			{
				LoadedAssets.Add(Result);
			}
		}
	}
}

FRPGVoidCoroutine URPGAssetLibrary::LoadAssetsByRPGIdAsync(UObject* WorldContextObject, TArray<FRPGId> Id, TArray<FName> Bundles,
	TSubclassOf<URPGPrimaryAsset> AssetClass, TArray<URPGPrimaryAsset*>& LoadedAssets, FLatentActionInfo LatentInfo)
{
	UObject* Context = IsValid(WorldContextObject) ? WorldContextObject : LatentInfo.CallbackTarget.Get();
	UWorld* World = IsValid(Context) ? Context->GetWorld() : nullptr;
	// A Blueprint latent call site shares its output storage while the action is pending.
	if (World && IsValid(LatentInfo.CallbackTarget) &&
		World->GetLatentActionManager().FindExistingAction<FPendingLatentAction>(LatentInfo.CallbackTarget, LatentInfo.UUID))
	{
		return {};
	}

	Id.RemoveAll([](const FRPGId& ItemId) { return !ItemId.ToPrimaryAssetId().IsValid(); });
	return LoadAssetsForBlueprint(Context, MoveTemp(Id), MoveTemp(Bundles), AssetClass, LoadedAssets, LatentInfo);
}

TSharedPtr<FStreamableHandle> URPGAssetLibrary::LoadAssetByRPGIdAsync(const FRPGId& Id, const TArray<FName>& Bundles, TFunction<void(URPGPrimaryAsset*)> OnResult)
{
	UObject* ExistingObject = GET_ASSET_BY_RPGID(Id);
	if (ExistingObject && Bundles.IsEmpty())
	{
		OnResult(Cast<URPGPrimaryAsset>(ExistingObject));
		return nullptr;
	}

	const FPrimaryAssetId PrimaryAssetId(FPrimaryAssetType(FName(Id.GetIdTypeString())), Id.Id);

	// Asset is not loaded, proceed with async loading
	TSharedPtr<FStreamableHandle> Handle = UAssetManager::Get().LoadPrimaryAsset(
		PrimaryAssetId,
		Bundles,
		FStreamableDelegate::CreateLambda([PrimaryAssetId, OnResult]()
			{
				UObject* LoadedObject = UAssetManager::Get().GetPrimaryAssetObject(PrimaryAssetId);
				URPGPrimaryAsset* Asset = Cast<URPGPrimaryAsset>(LoadedObject);
				OnResult(Asset);
			})
	);

	if (!Handle.IsValid())
	{
		UObject* Obj = GET_ASSET_BY_RPGID(Id);
		OnResult(Cast<URPGPrimaryAsset>(Obj));
		return nullptr;
	}

	return Handle;
}

TSharedPtr<FStreamableHandle> URPGAssetLibrary::LoadAssetArrayByRPGIdsAsync(const TArray<FRPGId>& Ids, const TArray<FName>& Bundles, TFunction<void(TArray<URPGPrimaryAsset*>)> OnResult)
{
	TArray<URPGPrimaryAsset*> LoadedAssets;
	TArray<FPrimaryAssetId> PrimaryAssetIds;
	for (const FRPGId& Id : Ids)
	{
		// Check if the asset is already loaded
		UObject* ExistingObject = GET_ASSET_BY_RPGID(Id);
		if (ExistingObject && Bundles.Num() == 0)
		{
			LoadedAssets.Add(Cast<URPGPrimaryAsset>(ExistingObject));
			continue;
		}

		FPrimaryAssetId PrimaryAssetId(FPrimaryAssetType(FName(Id.GetIdTypeString())), Id.Id);
		PrimaryAssetIds.Add(PrimaryAssetId);
	}

	if (LoadedAssets.Num() == Ids.Num())
	{
		// All assets are already loaded, return them
		OnResult(LoadedAssets);
		return nullptr;
	}

	// Asset is not loaded, proceed with async loading
	TSharedPtr<FStreamableHandle> Handle = UAssetManager::Get().LoadPrimaryAssets(
		PrimaryAssetIds,
		Bundles,
		FStreamableDelegate::CreateLambda([LoadedAssets, PrimaryAssetIds, OnResult]()
			{
				TArray<URPGPrimaryAsset*> OutAssets = LoadedAssets;
				for (const FPrimaryAssetId& Pid : PrimaryAssetIds)
				{
					UObject* LoadedObject = UAssetManager::Get().GetPrimaryAssetObject(Pid);
					URPGPrimaryAsset* Asset = Cast<URPGPrimaryAsset>(LoadedObject);
					if (Asset)
					{
						OutAssets.Add(Asset);
					}
					else
					{
						UE_LOG(LogRPGAssetLibrary, Warning, TEXT("Failed to load asset with ID: %s"), *Pid.ToString());
					}
				}
				
				OnResult(OutAssets);
			})
	);

	if (!Handle.IsValid())
	{
		TArray<URPGPrimaryAsset*> Results;
		for (const FRPGId& Id : Ids)
		{
			if (UObject* Obj = GET_ASSET_BY_RPGID(Id))
			{
				if (URPGPrimaryAsset* Asset = Cast<URPGPrimaryAsset>(Obj))
				{
					Results.Add(Asset);
				}
			}
		}
		
		OnResult(Results);
		return nullptr;
	}

	return Handle;
}

bool URPGAssetLibrary::IsValidRPGId(FRPGId Id)
{
	return Id.IsValid();
}

FName URPGAssetLibrary::Conv_RPGIdToName(FRPGId Id)
{
	return Id.Id;
}

FString URPGAssetLibrary::Conv_RPGIdToString(FRPGId Id)
{
	return Id.ToString();
}

URPGPrimaryAsset* URPGAssetLibrary::LoadAssetByRPGId(const FRPGId& Id)
{
	const FPrimaryAssetId PrimaryAssetId = Id.ToPrimaryAssetId();
	if (!PrimaryAssetId.IsValid()) { return nullptr; }

	UAssetManager& AssetManager = UAssetManager::Get();
	if (URPGPrimaryAsset* ExistingAsset = AssetManager.GetPrimaryAssetObject<URPGPrimaryAsset>(PrimaryAssetId))
	{
		return ExistingAsset;
	}

	if (TSharedPtr<FStreamableHandle> Handle = AssetManager.LoadPrimaryAsset(PrimaryAssetId))
	{
		Handle->WaitUntilComplete();
	}

	return AssetManager.GetPrimaryAssetObject<URPGPrimaryAsset>(PrimaryAssetId);
}

void URPGAssetLibrary::LoadAssetArrayByRPGIds(const TArray<FRPGId>& Ids, OUT TArray<URPGPrimaryAsset*>& OutAssets)
{
	for (const FRPGId& Id : Ids)
	{
		auto* Asset = LoadAssetByRPGId(Id);
		if (Asset)
		{
			OutAssets.Add(Asset);
		}
		else
		{
			UE_LOG(LogRPGAssetLibrary, Warning, TEXT("Failed to find asset with ID: %s"), *Id.ToString());
		}
	}
}

void URPGAssetLibrary::GetAllAssetsOfType(FName AssetType, OUT TArray<URPGPrimaryAsset*>& OutAssets)
{
	UAssetManager& Manager = UAssetManager::Get();
	TArray<FPrimaryAssetId> AssetIds;
	Manager.GetPrimaryAssetIdList(
		FPrimaryAssetType(FPrimaryAssetType(AssetType)),
		AssetIds
	);

	for (const FPrimaryAssetId& Id : AssetIds)
	{
		UObject* Obj = Manager.GetPrimaryAssetObject(Id);
		if (URPGPrimaryAsset* Casted = Cast<URPGPrimaryAsset>(Obj))
		{
			OutAssets.Add(Casted);
		}
	}
}
