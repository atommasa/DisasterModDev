// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Assets/RPGPrimaryAsset.h"
#include "Characters/EnemyEncounter.h"
#include "Conditions/RPGConditionQuery.h"
#include "Quests/QuestJournal.h"
#include "Rewards/GameplayRewards.h"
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
	// Unset categories are displayed under Other in the quest journal.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Quest", meta=(ShowOnlyInnerProperties))
	FQuestCategoryTag QuestCategory;

	// Empty prerequisites allow acceptance; configured expressions are checked before any quest events or goals start.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Conditions", meta=(ShowOnlyInnerProperties))
	FRPGConditionQuery Prerequisites;

	// Granted when a run reaches a successful End node.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Rewards", meta=(ShowOnlyInnerProperties))
	FGameplayRewards CompletionRewards;

	// Leave empty if an already defeated encounter may satisfy this Quest when accepted later.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Enemy Encounters")
	TArray<FEnemyEncounterKey> BlockAcceptanceWhenCleared;

	// Retire the chosen encounters on successful End, including any remaining enemies.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Enemy Encounters")
	TArray<FEnemyEncounterKey> RetireEncountersOnSuccess;
};
