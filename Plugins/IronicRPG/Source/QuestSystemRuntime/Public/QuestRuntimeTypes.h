// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "QuestObjective.h"
#include "DataTypes/RPGId.h"
#include "QuestRuntimeTypes.generated.h"

class UQuestInstance;

UENUM(BlueprintType)
enum class EQuestStatus : uint8 { Inactive, Active, Succeeded, Failed, Cancelled };

UENUM(BlueprintType)
enum class EQuestEndReason : uint8 { None, EndNode, CancelledByCaller, ObjectiveCancelled, ContextLost, WorldEnded, Shutdown, RuntimeError };

USTRUCT(BlueprintType)
struct QUESTSYSTEMRUNTIME_API FQuestObjectiveView
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintReadOnly, Category="Quest")
	FGuid GroupNodeId = FGuid();
	UPROPERTY(BlueprintReadOnly, Category="Quest")
	FGuid ObjectiveId = FGuid();
	UPROPERTY(BlueprintReadOnly, Category="Quest")
	FText DisplayName;
	UPROPERTY(BlueprintReadOnly, Category="Quest")
	FText Description;
	UPROPERTY(BlueprintReadOnly, Category="Quest")
	EQuestObjectiveRequirement Requirement = EQuestObjectiveRequirement::Required;
	UPROPERTY(BlueprintReadOnly, Category="Quest")
	EQuestObjectiveState State = EQuestObjectiveState::Inactive;
	UPROPERTY(BlueprintReadOnly, Category="Quest")
	float Progress = 0.f;
};

USTRUCT(BlueprintType)
struct QUESTSYSTEMRUNTIME_API FQuestHistoryEntry
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintReadOnly, Category="Quest")
	FRPGId QuestId;
	UPROPERTY(BlueprintReadOnly, Category="Quest")
	FGuid InstanceId = FGuid();
	UPROPERTY(BlueprintReadOnly, Category="Quest")
	FText DisplayName;
	UPROPERTY(BlueprintReadOnly, Category="Quest")
	EQuestStatus Status = EQuestStatus::Inactive;
	UPROPERTY(BlueprintReadOnly, Category="Quest")
	EQuestEndReason Reason = EQuestEndReason::None;
	UPROPERTY(BlueprintReadOnly, Category="Quest")
	FGuid LastNodeId = FGuid();
	UPROPERTY(BlueprintReadOnly, Category="Quest")
	TArray<FQuestObjectiveView> Objectives;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FQuestAccepted, UQuestInstance*, Quest);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FQuestGroupChanged, UQuestInstance*, Quest, FGuid, GroupNodeId);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FQuestObjectiveChanged, UQuestInstance*, Quest, const FQuestObjectiveView&, Objective);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FQuestEnded, UQuestInstance*, Quest, EQuestStatus, Status, EQuestEndReason, Reason);
