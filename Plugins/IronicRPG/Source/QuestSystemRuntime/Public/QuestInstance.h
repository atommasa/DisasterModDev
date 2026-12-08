// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Characters/EnemyEncounter.h"
#include "UObject/Object.h"
#include "QuestRuntimeTypes.h"
#include "QuestGraph.h"
#include "Narrative/NarrativePlaybackTypes.h"
#include "Rewards/GameplayRewards.h"
#include "TimerManager.h"
#include "QuestInstance.generated.h"

class UQuest;
class UQuestSubsystem;
class UDialogueSubsystem;
class UNarrativeSystemComponent;
class ADialogueTrigger;

// One accepted run. Definitions and live objectives are privately owned snapshots.
UCLASS(BlueprintType, NotBlueprintable, Transient)
class QUESTSYSTEMRUNTIME_API UQuestInstance : public UObject
{
	GENERATED_BODY()
	friend class UQuestSubsystem;
public:
	virtual UWorld* GetWorld() const override;
	UFUNCTION(BlueprintCallable, Category="Quest")
	bool CancelQuest();
	UFUNCTION(BlueprintPure, Category="Quest")
	FGuid GetInstanceId() const { return InstanceId; }
	UFUNCTION(BlueprintPure, Category="Quest")
	FRPGId GetQuestId() const { return QuestId; }
	UFUNCTION(BlueprintPure, Category="Quest")
	FText GetDisplayName() const { return DisplayName; }
	UFUNCTION(BlueprintPure, Category="Quest")
	EQuestStatus GetQuestStatus() const { return Status; }
	UFUNCTION(BlueprintPure, Category="Quest")
	EQuestEndReason GetEndReason() const { return EndReason; }
	UFUNCTION(BlueprintPure, Category="Quest")
	FGuid GetCurrentNodeId() const { return CurrentNodeId; }
	UFUNCTION(BlueprintPure, Category="Quest")
	FGuid GetCurrentGroupId() const { return CurrentGroupId; }
	UFUNCTION(BlueprintPure, Category="Quest")
	FText GetCurrentGroupName() const { return CurrentGroupName; }
	UFUNCTION(BlueprintPure, Category="Quest")
	UObject* GetContextObject() const { return Context.Get(); }
	// Live objects for the current group only. Use their reporting APIs, never modify the asset definition.
	UFUNCTION(BlueprintPure, Category="Quest")
	TArray<UQuestObjective*> GetCurrentObjectives() const;
	// Current and previously visited objective results, suitable for UI and session history.
	UFUNCTION(BlueprintPure, Category="Quest")
	TArray<FQuestObjectiveView> GetObjectiveViews() const { return ObjectiveViews; }
	UFUNCTION(BlueprintPure, Category="Quest")
	FString GetLastDiagnostic() const { return LastDiagnostic; }

	UFUNCTION(BlueprintPure, Category="Quest|Rewards")
	FQuestRewardResult GetRewardResult() const { return RewardResult; }
private:
	bool Prepare(UQuestSubsystem* Owner, TSubclassOf<UQuest> Class, UObject* InContext);
	void Start();
	bool RequestFinish(EQuestStatus Result, EQuestEndReason Reason, const FString& Diagnostic = FString());
	bool IsContextValid() const;
	void Pump();
	void EnterNode(FGuid NodeId);
	void EnterPlayDialogue(const FQuestCompiledNode& Node);
	void ResolveDialogue(EQuestFlowOutput Output, const FString& Diagnostic);
	void ReleaseDialogueWait(bool bStopPlayback);
	UFUNCTION()
	void HandleDialogueEnded(const FDialoguePlaybackInfo& Playback, ENarrativeEndReason Reason, const FString& Diagnostic);
	void EvaluateGroup();
	void CloseGroup();
	void Finalize(EQuestStatus Result, EQuestEndReason Reason);
	void UpdateObjective(UQuestObjective* Objective);
	void DispatchObjective(const FQuestObjectiveView& View);
	const FQuestCompiledNode* FindNode(FGuid NodeId) const;
	FGuid FindTarget(const FQuestCompiledNode& Node, EQuestFlowOutput Output) const;
	UFUNCTION()
	void HandleObjectiveProgress(UQuestObjective* Objective, float Progress);
	UFUNCTION()
	void HandleObjectiveFinished(UQuestObjective* Objective, EQuestObjectiveState Result);
public:
	UPROPERTY(BlueprintAssignable, Transient, Category="Quest")
	FQuestGroupChanged OnGroupChanged;
	UPROPERTY(BlueprintAssignable, Transient, Category="Quest")
	FQuestObjectiveChanged OnObjectiveChanged;
	UPROPERTY(BlueprintAssignable, Transient, Category="Quest")
	FQuestEnded OnFinished;
private:
	UPROPERTY(Transient)
	TWeakObjectPtr<UQuestSubsystem> Manager;
	UPROPERTY(Transient)
	TSubclassOf<UQuest> QuestClass;
	UPROPERTY(Transient)
	FRPGId QuestId;
	UPROPERTY(Transient)
	TObjectPtr<UQuestGraph> Graph;
	UPROPERTY(Transient)
	TWeakObjectPtr<UObject> Context;
	UPROPERTY(Transient)
	TWeakObjectPtr<UWorld> ExecutionWorld;
	// Captured by Grant Quest, without replacing Context or keeping a scene actor alive.
	UPROPERTY(Transient)
	TWeakObjectPtr<ADialogueTrigger> DialogueSourceTrigger;
	UPROPERTY(Transient)
	TSubclassOf<UDialogue> DialogueSourceClass;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UQuestObjective>> CurrentObjectives;
	UPROPERTY(Transient)
	TArray<FQuestObjectiveView> ObjectiveViews;
	FGuid InstanceId;
	FGuid CurrentNodeId;
	FGuid CurrentGroupId;
	FText DisplayName;
	FText Description;
	FGameplayTag Category;
	FText CurrentGroupName;
	FString LastDiagnostic;
	FGameplayRewards CompletionRewards;
	TArray<FEnemyEncounterKey> RetireEncountersOnSuccess;
	FQuestRewardResult RewardResult;
	EQuestStatus Status = EQuestStatus::Inactive;
	EQuestEndReason EndReason = EQuestEndReason::None;
	TMap<FGuid, int32> NodeIndices;
	TMap<UQuestObjective*, int32> ViewIndices;
	TSet<FGuid> VisitedNodes;
	TArray<FQuestObjectiveView> PendingViews;
	int32 NotificationIndex = 0;
	FGuid PendingNodeId;
	TWeakObjectPtr<UDialogueSubsystem> DialogueService;
	TWeakObjectPtr<UNarrativeSystemComponent> DialogueComponent;
	FGuid DialoguePlaybackId;
	FTimerHandle DialogueContinuation;
	bool bStarted = false;
	bool bPumping = false;
	bool bClosingGroup = false;
	bool bEvaluateGroup = false;
	bool bFinishRequested = false;
	EQuestStatus RequestedStatus = EQuestStatus::Inactive;
	EQuestEndReason RequestedReason = EQuestEndReason::None;
};
