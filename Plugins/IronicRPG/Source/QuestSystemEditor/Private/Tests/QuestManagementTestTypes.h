// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "Quest.h"
#include "QuestInstance.h"
#include "QuestSubsystem.h"
#include "Tests/QuestObjectiveTestTypes.h"
#include "GameFramework/Actor.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "Narrative/Dialogue.h"
#include "NarrativeRuntimeGraph.h"
#include "QuestManagementTestTypes.generated.h"

// Native fixtures exercise synchronous graph reentrancy through the private loaded-class implementation.
struct FQuestSubsystemTestAccess
{
	static UQuestInstance* Accept(UQuestSubsystem* Service, TSubclassOf<UQuest> Class, UObject* Context = nullptr)
	{ return Service->AcceptLoadedQuestClass(Class, Context); }
};

UCLASS(Hidden, NotBlueprintable)
class UQuestManagementTestDialogue : public UDialogue
{
	GENERATED_BODY()
public:
	UQuestManagementTestDialogue()
	{
		bAllowReplay = true;
		DefaultInteractionMode = EDialogueInteractionMode::FreeMovement;
	}

	virtual const UNarrativeRuntimeGraph* GetRuntimeGraph() const override
	{
		return GetDefault<UQuestManagementTestDialogue>()->TestGraph;
	}

	UPROPERTY()
	TObjectPtr<UNarrativeRuntimeGraph> TestGraph;
};

UCLASS(Hidden)
class AQuestPrerequisiteTestContext : public AActor
{
	GENERATED_BODY()
public:
	bool bAllowed = false;
	bool bCancelWhileEvaluating = false;
	bool bRequestWhileEvaluating = false;
	int32 Evaluations = 0;
	EQuestAcceptState NestedState = EQuestAcceptState::Pending;
};

UCLASS(Hidden, NotBlueprintable)
class UQuestPrerequisiteTestCondition : public URPGCondition
{
	GENERATED_BODY()
public:
	virtual bool ExecuteCondition_Implementation() const override
	{
		auto* Actor = Cast<AQuestPrerequisiteTestContext>(GetContextObject());
		auto* Quest = Cast<UQuest>(GetSourceObject());
		if (!Actor || !Quest || !GetWorld()) { return false; }
		++Actor->Evaluations;
		auto* Service = GetWorld()->GetGameInstance()->GetSubsystem<UQuestSubsystem>();
		if (Actor->bRequestWhileEvaluating)
		{ Actor->NestedState = Service->RequestAcceptQuest(Quest->GetId(), Actor)->GetState(); }
		if (Actor->bCancelWhileEvaluating) { Service->CancelQuest(Quest->GetId()); }
		return Actor->bAllowed;
	}
};

UCLASS(Hidden, NotBlueprintable)
class UQuestManagementTestDefinition : public UQuest
{
	GENERATED_BODY()
public:
	UQuestManagementTestDefinition() { Id = FRPGId(TEXT("q9898")); }
	virtual const UQuestGraph* GetRuntimeGraph() const override { return TestGraph; }
public:
	UPROPERTY()
	TObjectPtr<UQuestGraph> TestGraph;
};

UCLASS(Hidden, NotBlueprintable)
class UQuestManagementTestOtherDefinition : public UQuestManagementTestDefinition
{
	GENERATED_BODY()
public:
	UQuestManagementTestOtherDefinition() { Id = FRPGId(TEXT("q9899")); }
};

UCLASS(Hidden, NotBlueprintable)
class UQuestManagementTestGoal : public UQuestObjectiveLogicTest
{
	GENERATED_BODY()
public:
	virtual void OnActivated_Implementation() override
	{
		Super::OnActivated_Implementation();
		if (bCancelOnActivate) { CastChecked<UQuestInstance>(GetOuter())->CancelQuest(); }
	}
	virtual void OnDeactivated_Implementation(EQuestObjectiveState Result) override
	{
		Super::OnDeactivated_Implementation(Result);
		if (bCompleteSiblingOnCleanup)
		{
			for (auto* Goal : CastChecked<UQuestInstance>(GetOuter())->GetCurrentObjectives())
			{
				if (Goal != this && Goal->CompleteObjective()) { bCompletedSibling = true; }
			}
		}
	}
public:
	UPROPERTY()
	bool bCancelOnActivate = false;
	UPROPERTY()
	bool bCompleteSiblingOnCleanup = false;
	UPROPERTY(Transient, DuplicateTransient)
	bool bCompletedSibling = false;
};

UCLASS(Hidden)
class UQuestManagementTestObserver : public UObject
{
	GENERATED_BODY()
public:
	UFUNCTION()
	void Accepted(UQuestInstance* Quest)
	{
		++Accepts;
		bRegisteredBeforeActivation = Service->GetActiveQuest(Quest->GetQuestId()) == Quest && Quest->GetCurrentObjectives().IsEmpty();
		if (bCancelOnAccepted) { Quest->CancelQuest(); }
	}
	UFUNCTION()
	void Group(UQuestInstance* Quest, FGuid GroupId)
	{
		++Groups;
		Goals.Append(Quest->GetCurrentObjectives());
		if (bCancelOnGroup) { Quest->CancelQuest(); }
	}
	UFUNCTION()
	void Progress(UQuestInstance* Quest, const FQuestObjectiveView& View)
	{
		++Updates;
		if (bCancelOnProgress && View.Progress > 0.f) { Quest->CancelQuest(); }
		if (bCollectOnProgress) { CollectGarbage(RF_NoFlags); }
	}
	UFUNCTION()
	void Ended(UQuestInstance* Quest, EQuestStatus Status, EQuestEndReason Reason)
	{
		++Ends;
		bHistoryReadyAtEnd = Service->GetQuestHistory(Quest->GetQuestId()).Num() == Ends;
		bClassReleasedAtEnd = !Service->HasActiveQuest(Quest->GetQuestId());
		if (bReacceptOnEnd)
		{
			bReacceptOnEnd = false;
			Replacement = FQuestSubsystemTestAccess::Accept(Service, UQuestManagementTestDefinition::StaticClass());
		}
		if (bCollectOnEnd) { CollectGarbage(RF_NoFlags); }
	}
	UFUNCTION()
	void AsyncFinished(UQuestInstance* Quest, EQuestAcceptState State, const FString& Diagnostic)
	{
		++AsyncCompletions;
		AsyncQuest = Quest; AsyncState = State; AsyncDiagnostic = Diagnostic;
	}
public:
	UPROPERTY()
	TObjectPtr<UQuestSubsystem> Service;
	UPROPERTY()
	TArray<TObjectPtr<UQuestObjective>> Goals;
	UPROPERTY()
	TObjectPtr<UQuestInstance> Replacement;
	UPROPERTY()
	TObjectPtr<UQuestInstance> AsyncQuest;
	int32 AsyncCompletions = 0;
	EQuestAcceptState AsyncState = EQuestAcceptState::Pending;
	FString AsyncDiagnostic;
	int32 Accepts = 0;
	int32 Groups = 0;
	int32 Updates = 0;
	int32 Ends = 0;
	bool bRegisteredBeforeActivation = false;
	bool bHistoryReadyAtEnd = false;
	bool bClassReleasedAtEnd = false;
	bool bCancelOnAccepted = false;
	bool bCancelOnGroup = false;
	bool bCancelOnProgress = false;
	bool bReacceptOnEnd = false;
	bool bCollectOnEnd = false;
	bool bCollectOnProgress = false;
};
