// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Assets/RPGPrimaryAsset.h"
#include "Conditions/RPGConditionQuery.h"
#include "Quest.generated.h"

class UQuestGraph;

// Immutable Quest definition and Blueprint extension point. QuestInstance owns each accepted run.
UCLASS(BlueprintType, Blueprintable)
class QUESTSYSTEMRUNTIME_API UQuest : public URPGPrimaryAsset
{
	GENERATED_BODY()
	DEFINE_ASSET_TYPE(Quest, q)
	friend class UQuestBlueprint;

public:
	virtual void PostLoad() override;
	virtual UWorld* GetWorld() const override;
	virtual const UQuestGraph* GetRuntimeGraph() const;
	virtual bool UsesBlueprintAssets() const override;
	virtual UClass* GetAssetTypeClass() const override { return UQuest::StaticClass(); }
#if WITH_EDITOR
	virtual void PostCDOCompiled(const FPostCDOCompiledContext& Context) override;
	virtual void PostEditChangeProperty(FPropertyChangedEvent& Event) override;
	virtual void SynchronizeAssetIdentity() override;
#endif
public:
	// Empty prerequisites allow acceptance; configured expressions are checked before any quest events or goals start.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Conditions", meta=(ShowOnlyInnerProperties))
	FRPGConditionQuery Prerequisites;
};
