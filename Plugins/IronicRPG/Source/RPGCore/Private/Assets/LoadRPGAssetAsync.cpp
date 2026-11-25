// Copyright Ironic Studio. All Rights Reserved.

#include "Assets/LoadRPGAssetAsync.h"

#include "Assets/RPGPrimaryAsset.h"
#include "Engine/AssetManager.h"
#include "Engine/Engine.h"
#include "Engine/World.h"

void URPGAssetLoadAction::Initialize(UObject* WorldContextObject, TArray<FRPGId> InIds, TSubclassOf<URPGPrimaryAsset> InAssetClass,
	TArray<FName> InBundles)
{
	SetFlags(RF_StrongRefOnFrame);
	Context = WorldContextObject;
	RequestWorld = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull) : nullptr;
	Ids = MoveTemp(InIds);
	RequestedClass = InAssetClass ? InAssetClass.Get() : URPGPrimaryAsset::StaticClass();
	Bundles = MoveTemp(InBundles);
	if (UWorld* World = RequestWorld.Get())
	{
		RegisterWithGameInstance(World->GetGameInstance());
	}
}

void URPGAssetLoadAction::Activate()
{
	if (bStarted) { return; }
	bStarted = true;
	if (!Context.IsValid() || !RequestWorld.IsValid())
	{
		bCompleted = true;
		BroadcastResult({}, Ids);
		SetReadyToDestroy();
		return;
	}

	UAssetManager& Manager = UAssetManager::Get();
	const FName DesiredAssetType = RequestedClass->GetDefaultObject<URPGPrimaryAsset>()->GetAssetType();
	PrimaryAssetIds.Reserve(Ids.Num());
	ResidentAssets.SetNum(Ids.Num());
	RequestedLoads.Init(false, Ids.Num());
	TSet<FPrimaryAssetId> ToLoad;
	for (int32 Index = 0; Index < Ids.Num(); ++Index)
	{
		FPrimaryAssetId PrimaryId = Ids[Index].ToPrimaryAssetId();
		if (!DesiredAssetType.IsNone() && PrimaryId.PrimaryAssetType != FPrimaryAssetType(DesiredAssetType)) { PrimaryId = {}; }
		PrimaryAssetIds.Add(PrimaryId);
		if (!PrimaryId.IsValid()) { continue; }
		if (URPGPrimaryAsset* Asset = URPGPrimaryAsset::ResolveDefinition(Manager.GetPrimaryAssetObject(PrimaryId)))
		{
			ResidentAssets[Index] = Asset;
			if (Bundles.IsEmpty() || !Asset->IsA(RequestedClass)) { continue; }
		}
		if (Manager.GetPrimaryAssetPath(PrimaryId).IsValid())
		{
			RequestedLoads[Index] = true;
			ToLoad.Add(PrimaryId);
		}
	}

	if (ToLoad.IsEmpty())
	{
		Complete();
		return;
	}

	const auto LoadHandle = Manager.LoadPrimaryAssets(ToLoad.Array(), Bundles, FAssetManagerLoadParams{});
	if (!LoadHandle)
	{
		Complete();
		return;
	}

	// Use a separate completion handle so asset-manager tracking can watch the underlying request.
	FStreamableAsyncLoadParams Params;
	Params.OnComplete = FStreamableDelegateWithHandle::CreateUObject(this, &URPGAssetLoadAction::Complete);
	Params.OnCancel = Params.OnComplete;
	auto Handle = Manager.GetStreamableManager().CreateCombinedHandle({ LoadHandle }, TEXT("RPG Asset Async"),
		EStreamableManagerCombinedHandleOptions::None, MoveTemp(Params));
	// The streamable manager can finish while the load call is still on the stack.
	if (bCompleted) { return; }
	ActiveHandle = MoveTemp(Handle);
	if (!ActiveHandle) { Complete(); }
}

void URPGAssetLoadAction::Complete(TSharedPtr<FStreamableHandle> CompletedHandle)
{
	if (bCompleted) { return; }
	bCompleted = true;
	UWorld* World = RequestWorld.Get();
	if (Context.IsValid() && World && !World->bIsTearingDown)
	{
		UAssetManager& Manager = UAssetManager::Get();
		TArray<URPGPrimaryAsset*> LoadedAssets;
		TArray<FRPGId> FailedIds;
		const bool bCanceled = CompletedHandle && CompletedHandle->WasCanceled();
		for (int32 Index = 0; Index < Ids.Num(); ++Index)
		{
			if (bCanceled && RequestedLoads[Index])
			{
				FailedIds.Add(Ids[Index]);
				continue;
			}
			URPGPrimaryAsset* Asset = ResidentAssets[Index];
			if (!Asset && PrimaryAssetIds[Index].IsValid())
			{
				Asset = URPGPrimaryAsset::ResolveDefinition(Manager.GetPrimaryAssetObject(PrimaryAssetIds[Index]));
			}
			if (Asset && Asset->IsA(RequestedClass))
			{
				LoadedAssets.Add(Asset);
			}
			else
			{
				FailedIds.Add(Ids[Index]);
			}
		}
		BroadcastResult(LoadedAssets, FailedIds);
	}
	ResidentAssets.Reset();
	ActiveHandle.Reset();
	SetReadyToDestroy();
}

ULoadRPGAssetAsync* ULoadRPGAssetAsync::LoadRPGAssetByIdAsync(UObject* WorldContextObject, FRPGId Id, TSubclassOf<URPGPrimaryAsset> AssetClass,
	TArray<FName> Bundles)
{
	auto* Action = NewObject<ULoadRPGAssetAsync>();
	Action->Initialize(WorldContextObject, { Id }, AssetClass, MoveTemp(Bundles));
	return Action;
}

void ULoadRPGAssetAsync::BroadcastResult(const TArray<URPGPrimaryAsset*>& LoadedAssets, const TArray<FRPGId>& FailedIds)
{
	if (!LoadedAssets.IsEmpty()) { OnSuccess.Broadcast(LoadedAssets[0]); }
	else { OnFailure.Broadcast(nullptr); }
}

ULoadRPGAssetsAsync* ULoadRPGAssetsAsync::LoadRPGAssetsByIdsAsync(UObject* WorldContextObject, TArray<FRPGId> Ids,
	TSubclassOf<URPGPrimaryAsset> AssetClass, TArray<FName> Bundles)
{
	auto* Action = NewObject<ULoadRPGAssetsAsync>();
	Action->Initialize(WorldContextObject, MoveTemp(Ids), AssetClass, MoveTemp(Bundles));
	return Action;
}

TArray<URPGPrimaryAsset*> ULoadRPGAssetsAsync::TypeLoadedAssets(const TArray<URPGPrimaryAsset*>& LoadedAssets, TSubclassOf<URPGPrimaryAsset> AssetClass)
{
	return LoadedAssets.FilterByPredicate([AssetClass](const URPGPrimaryAsset* Asset) { return Asset && (!AssetClass || Asset->IsA(AssetClass)); });
}

void ULoadRPGAssetsAsync::BroadcastResult(const TArray<URPGPrimaryAsset*>& LoadedAssets, const TArray<FRPGId>& FailedIds)
{
	OnCompleted.Broadcast(LoadedAssets, FailedIds);
}
