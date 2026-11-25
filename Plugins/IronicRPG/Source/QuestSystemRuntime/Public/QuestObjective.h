// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "Tickable.h"
#include "QuestObjective.generated.h"

class UQuestObjective;

UENUM(BlueprintType)
enum class EQuestObjectiveRequirement : uint8 { Required, Optional };

UENUM(BlueprintType)
enum class EQuestObjectiveEvaluation : uint8 { Pending, Succeeded, Failed };

UENUM(BlueprintType)
enum class EQuestObjectiveState : uint8 { Inactive, Active, Succeeded, Failed, Cancelled };

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FQuestObjectiveProgressChanged, UQuestObjective*, Objective, float, Progress);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FQuestObjectiveFinished, UQuestObjective*, Objective, EQuestObjectiveState, Result);

// Inline reusable definition. Execute a separate instance so authored and compiled settings remain unchanged.
UCLASS(Abstract, BlueprintType, Blueprintable, EditInlineNew, DefaultToInstanced)
class QUESTSYSTEMRUNTIME_API UQuestObjective : public UObject, public FTickableGameObject
{
	GENERATED_BODY()
	friend class UQuestInstance;

public:
	UQuestObjective();
	virtual void PostInitProperties() override;
	virtual void BeginDestroy() override;
	virtual UWorld* GetWorld() const override;
	virtual void Tick(float DeltaSeconds) override final;
	virtual bool IsTickable() const override final;
	virtual bool IsTickableWhenPaused() const override final { return false; }
	virtual bool IsTickableInEditor() const override final { return false; }
	virtual UWorld* GetTickableGameObjectWorld() const override final { return GetWorld(); }
	virtual TStatId GetStatId() const override final;
	virtual FText GetDisplayLabel() const;
	virtual bool ValidateDefinition(FString& Diagnostic) const { Diagnostic.Reset(); return true; }

	// Clone a definition under a live owner; each instance supports one activation and one terminal result.
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="Quest|Objective", meta=(DefaultToSelf="Owner"))
	UQuestObjective* CreateExecutionInstance(UObject* Owner) const;

	UFUNCTION(BlueprintCallable, Category="Quest|Objective")
	bool ActivateObjective(UObject* ContextObject = nullptr);

	// Evaluate after activation or when a relevant gameplay event changes the objective's conditions.
	UFUNCTION(BlueprintCallable, Category="Quest|Objective")
	bool RefreshObjective();

	// Normalized UI progress; reporting 1 does not automatically complete an objective.
	UFUNCTION(BlueprintCallable, Category="Quest|Objective")
	bool ReportProgress(float NewProgress);

	UFUNCTION(BlueprintCallable, Category="Quest|Objective")
	bool CompleteObjective();

	UFUNCTION(BlueprintCallable, Category="Quest|Objective")
	bool FailObjective();

	UFUNCTION(BlueprintCallable, Category="Quest|Objective")
	bool CancelObjective();

	UFUNCTION(BlueprintPure, Category="Quest|Objective")
	bool IsExecutionInstance() const { return bExecutionInstance; }

	UFUNCTION(BlueprintPure, Category="Quest|Objective")
	EQuestObjectiveState GetObjectiveState() const { return State; }

	UFUNCTION(BlueprintPure, Category="Quest|Objective")
	float GetProgress() const { return Progress; }

	UFUNCTION(BlueprintPure, Category="Quest|Objective")
	UObject* GetContextObject() const { return ExecutionContext.Get(); }

protected:
	// Update continuous measurements, then the wrapper evaluates once if still active. No ticks while paused or after cleanup.
	UFUNCTION(BlueprintNativeEvent, Category="Quest|Objective", meta=(BlueprintProtected, ForceAsFunction))
	void OnTick(float DeltaSeconds);
	virtual void OnTick_Implementation(float DeltaSeconds) {}

	// Bind gameplay events or start custom work. State and context are available before this callback.
	UFUNCTION(BlueprintNativeEvent, Category="Quest|Objective", meta=(BlueprintProtected))
	void OnActivated();
	virtual void OnActivated_Implementation() {}

	// Return Pending while waiting; the wrapper resolves Succeeded or Failed exactly once.
	UFUNCTION(BlueprintNativeEvent, Category="Quest|Objective", meta=(BlueprintProtected, ForceAsFunction))
	EQuestObjectiveEvaluation EvaluateObjective();
	virtual EQuestObjectiveEvaluation EvaluateObjective_Implementation() { return EQuestObjectiveEvaluation::Pending; }

	// Release subscriptions and custom work synchronously. Context remains available during cleanup.
	UFUNCTION(BlueprintNativeEvent, Category="Quest|Objective", meta=(BlueprintProtected))
	void OnDeactivated(EQuestObjectiveState Result);
	virtual void OnDeactivated_Implementation(EQuestObjectiveState Result) {}

private:
	bool Finish(EQuestObjectiveState Result);

public:
	UPROPERTY(BlueprintReadOnly, Category="Objective")
	FGuid ObjectiveId;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Objective")
	FText DisplayName;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Objective", meta=(MultiLine="true"))
	FText Description;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Objective")
	EQuestObjectiveRequirement Requirement = EQuestObjectiveRequirement::Required;

	// Opt in to OnTick followed by automatic evaluation every game frame while this execution instance is active.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Objective|Tick")
	bool bTickEnabled = false;

	UPROPERTY(BlueprintAssignable, Transient, DuplicateTransient, Category="Quest|Objective")
	FQuestObjectiveProgressChanged OnProgressChanged;

	UPROPERTY(BlueprintAssignable, Transient, DuplicateTransient, Category="Quest|Objective")
	FQuestObjectiveFinished OnFinished;

private:
	UPROPERTY(Transient, DuplicateTransient)
	bool bTickRegistered = false;

	UPROPERTY(Transient, DuplicateTransient)
	bool bTicking = false;

	UPROPERTY(Transient, DuplicateTransient)
	bool bExecutionInstance = false;

	UPROPERTY(Transient, DuplicateTransient)
	bool bEvaluating = false;

	UPROPERTY(Transient, DuplicateTransient)
	bool bAcceptingReports = true;

	UPROPERTY(Transient, DuplicateTransient)
	EQuestObjectiveState State = EQuestObjectiveState::Inactive;

	UPROPERTY(Transient, DuplicateTransient)
	float Progress = 0.f;

	UPROPERTY(Transient, DuplicateTransient)
	TWeakObjectPtr<UObject> ExecutionContext;
};
