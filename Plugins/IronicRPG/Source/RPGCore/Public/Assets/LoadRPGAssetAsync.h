// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "DataTypes/RPGId.h"
#include "Kismet/BlueprintAsyncActionBase.h"
#include "LoadRPGAssetAsync.generated.h"

struct FStreamableHandle;
class URPGPrimaryAsset;
class UWorld;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FRPGAssetLoadResult, URPGPrimaryAsset*, LoadedAsset);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FRPGAssetBatchLoadResult, const TArray<URPGPrimaryAsset*>&, LoadedAssets,
	const TArray<FRPGId>&, FailedIds);

UCLASS(Abstract)
class RPGCORE_API URPGAssetLoadAction : public UBlueprintAsyncActionBase
{
	GENERATED_BODY()

public:
	virtual void Activate() override;

protected:
	void Initialize(UObject* WorldContextObject, TArray<FRPGId> InIds, TSubclassOf<URPGPrimaryAsset> InAssetClass, TArray<FName> InBundles);
	virtual void BroadcastResult(const TArray<URPGPrimaryAsset*>& LoadedAssets, const TArray<FRPGId>& FailedIds) {}

private:
	void Complete(TSharedPtr<FStreamableHandle> CompletedHandle = nullptr);

private:
	TWeakObjectPtr<UObject> Context;
	TWeakObjectPtr<UWorld> RequestWorld;
	TArray<FRPGId> Ids;
	TArray<FPrimaryAssetId> PrimaryAssetIds;
	TArray<FName> Bundles;
	TBitArray<> RequestedLoads;
	TSharedPtr<FStreamableHandle> ActiveHandle;
	bool bStarted = false;
	bool bCompleted = false;

	UPROPERTY()
	TSubclassOf<URPGPrimaryAsset> RequestedClass;

	UPROPERTY()
	TArray<TObjectPtr<URPGPrimaryAsset>> ResidentAssets;
};

UCLASS(meta=(HasDedicatedAsyncNode, HideThen))
class RPGCORE_API ULoadRPGAssetAsync : public URPGAssetLoadAction
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category="RPG|Assets", meta=(BlueprintInternalUseOnly="true", WorldContext="WorldContextObject",
		DisplayName="Load RPG Asset by ID Async", RPGAssetOutput="LoadedAsset", AdvancedDisplay="Bundles", AutoCreateRefTerm="Bundles"))
	static ULoadRPGAssetAsync* LoadRPGAssetByIdAsync(UObject* WorldContextObject, FRPGId Id, TSubclassOf<URPGPrimaryAsset> AssetClass,
		TArray<FName> Bundles);

public:
	UPROPERTY(BlueprintAssignable)
	FRPGAssetLoadResult OnSuccess;

	UPROPERTY(BlueprintAssignable)
	FRPGAssetLoadResult OnFailure;

protected:
	virtual void BroadcastResult(const TArray<URPGPrimaryAsset*>& LoadedAssets, const TArray<FRPGId>& FailedIds) override;
};

UCLASS(meta=(HasDedicatedAsyncNode, HideThen))
class RPGCORE_API ULoadRPGAssetsAsync : public URPGAssetLoadAction
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable, Category="RPG|Assets", meta=(BlueprintInternalUseOnly="true", WorldContext="WorldContextObject",
		DisplayName="Load RPG Assets by IDs Async", RPGAssetOutput="LoadedAssets", RPGAssetArrayAdapter="TypeLoadedAssets",
		AdvancedDisplay="Bundles", AutoCreateRefTerm="Ids,Bundles"))
	static ULoadRPGAssetsAsync* LoadRPGAssetsByIdsAsync(UObject* WorldContextObject, TArray<FRPGId> Ids,
		TSubclassOf<URPGPrimaryAsset> AssetClass, TArray<FName> Bundles);

	// Bridges the delegate's reflected base array to the Blueprint node's selected output type.
	UFUNCTION(BlueprintPure, meta=(BlueprintInternalUseOnly="true", DeterminesOutputType="AssetClass"))
	static TArray<URPGPrimaryAsset*> TypeLoadedAssets(const TArray<URPGPrimaryAsset*>& LoadedAssets, TSubclassOf<URPGPrimaryAsset> AssetClass);

public:
	// Successful assets are in input order. Missing, invalid and mismatched entries are listed in FailedIds.
	UPROPERTY(BlueprintAssignable)
	FRPGAssetBatchLoadResult OnCompleted;

protected:
	virtual void BroadcastResult(const TArray<URPGPrimaryAsset*>& LoadedAssets, const TArray<FRPGId>& FailedIds) override;
};
