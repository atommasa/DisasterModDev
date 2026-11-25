// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "QuestObjective.h"
#include "UObject/UObjectGlobals.h"
#include "QuestObjectiveTestTypes.generated.h"

// Editor-only fixtures. Production objectives derive from the Runtime base or its Blueprint children.
UCLASS(Hidden, EditInlineNew, DefaultToInstanced)
class UQuestObjectiveTestSettings : public UObject
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, Category="Test")
	int32 Value = 7;
};

UCLASS(Hidden, NotBlueprintable)
class UQuestObjectiveTest : public UQuestObjective
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, Category="Test")
	int32 TargetCount = 3;

	UPROPERTY(EditAnywhere, Instanced, Category="Test")
	TObjectPtr<UQuestObjectiveTestSettings> Settings;
};

UCLASS(Hidden, NotBlueprintable)
class UQuestObjectiveLogicTest : public UQuestObjectiveTest
{
	GENERATED_BODY()
public:
	virtual void OnActivated_Implementation() override
	{
		++Activations;
		if (bCompleteOnActivate) { CompleteObjective(); }
	}
	virtual EQuestObjectiveEvaluation EvaluateObjective_Implementation() override
	{
		++Evaluations;
		bNestedRefreshAccepted = RefreshObjective();
		return Evaluation;
	}
	virtual void OnDeactivated_Implementation(EQuestObjectiveState Result) override
	{
		++Deactivations;
		bContextAvailableDuringCleanup = GetContextObject() != nullptr;
		bNestedCompleteAccepted = CompleteObjective();
	}
public:
	UPROPERTY()
	bool bCompleteOnActivate = false;
	UPROPERTY()
	EQuestObjectiveEvaluation Evaluation = EQuestObjectiveEvaluation::Pending;
	UPROPERTY(Transient, DuplicateTransient)
	int32 Activations = 0;
	UPROPERTY(Transient, DuplicateTransient)
	int32 Evaluations = 0;
	UPROPERTY(Transient, DuplicateTransient)
	int32 Deactivations = 0;
	UPROPERTY(Transient, DuplicateTransient)
	bool bNestedRefreshAccepted = false;
	UPROPERTY(Transient, DuplicateTransient)
	bool bContextAvailableDuringCleanup = false;
	UPROPERTY(Transient, DuplicateTransient)
	bool bNestedCompleteAccepted = false;
};

UCLASS(Hidden)
class UQuestObjectiveTestObserver : public UObject
{
	GENERATED_BODY()
public:
	UFUNCTION()
	void HandleProgress(UQuestObjective* Objective, float Value)
	{
		++ProgressEvents; LastProgress = Value;
		if (bCompleteOnProgress) { Objective->CompleteObjective(); }
	}
	UFUNCTION()
	void HandleFinished(UQuestObjective* Objective, EQuestObjectiveState Result)
	{
		++Finishes; LastResult = Result;
		bNestedFinishAccepted = Objective->FailObjective();
		if (bCollectOnFinish) { CollectGarbage(RF_NoFlags); }
	}
public:
	UPROPERTY()
	int32 Finishes = 0;
	UPROPERTY()
	int32 ProgressEvents = 0;
	UPROPERTY()
	float LastProgress = 0.f;
	UPROPERTY()
	EQuestObjectiveState LastResult = EQuestObjectiveState::Inactive;
	UPROPERTY()
	bool bNestedFinishAccepted = false;
	UPROPERTY()
	bool bCompleteOnProgress = false;
	UPROPERTY()
	bool bCollectOnFinish = false;
};

UCLASS(Hidden, NotBlueprintable)
class UQuestObjectiveTickTest : public UQuestObjectiveLogicTest
{
	GENERATED_BODY()
public:
	virtual void OnTick_Implementation(float DeltaSeconds) override
	{
		++Ticks;
		Distance += DeltaSeconds * 100.f;
		ReportProgress(Distance / TargetDistance);
		Tick(DeltaSeconds); // The wrapper must reject a recursive call from custom logic.
	}
	virtual EQuestObjectiveEvaluation EvaluateObjective_Implementation() override
	{
		Super::EvaluateObjective_Implementation();
		return Distance >= TargetDistance ? EQuestObjectiveEvaluation::Succeeded : EQuestObjectiveEvaluation::Pending;
	}
public:
	UPROPERTY()
	float TargetDistance = 100.f;
	UPROPERTY(Transient, DuplicateTransient)
	float Distance = 0.f;
	UPROPERTY(Transient, DuplicateTransient)
	int32 Ticks = 0;
};
