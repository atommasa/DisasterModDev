// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "GameFramework/Actor.h"
#include "Items/ItemAsset.h"
#include "RPGAssetAsyncTestActor.generated.h"

UCLASS()
class ARPGAssetAsyncTestActor : public AActor
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintCallable)
	void RecordItem(UItemAsset* Asset) { Items.Add(Asset); }

	UFUNCTION()
	void RecordNativeItem(URPGPrimaryAsset* Asset) { RecordItem(Cast<UItemAsset>(Asset)); }

	UFUNCTION(BlueprintCallable)
	void RecordBatch(const TArray<UItemAsset*>& Assets, const TArray<FRPGId>& FailedIds)
	{
		++BatchCount;
		Batch = Assets;
		MissingIds = FailedIds;
	}

public:
	UPROPERTY()
	TArray<TObjectPtr<UItemAsset>> Items;

	UPROPERTY()
	TArray<UItemAsset*> Batch;

	int32 BatchCount = 0;
	TArray<FRPGId> MissingIds;
};
