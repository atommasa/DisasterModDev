// Copyright Ironic Studio. All Rights Reserved.
#include "QuestObjective.h"
#include "UObject/StrongObjectPtr.h"
#include "Engine/World.h"

UQuestObjective::UQuestObjective() : FTickableGameObject(ETickableTickType::Never) {}

void UQuestObjective::BeginDestroy()
{
	bTickRegistered = false;
	SetTickableTickType(ETickableTickType::Never);
	Super::BeginDestroy();
}

TStatId UQuestObjective::GetStatId() const { RETURN_QUICK_DECLARE_CYCLE_STAT(UQuestObjective, STATGROUP_Tickables); }

bool UQuestObjective::IsTickable() const
{
	const UWorld* World = GetWorld();
	return bTickRegistered && bTickEnabled && bExecutionInstance && bAcceptingReports && !bTicking && !bEvaluating &&
		State == EQuestObjectiveState::Active && !IsTemplate() && IsValid(this) && World && World->IsGameWorld() &&
		!World->bIsTearingDown && !World->IsBeingCleanedUp() && !World->IsPaused();
}

void UQuestObjective::Tick(float DeltaSeconds)
{
	if (!IsTickable() || !FMath::IsFinite(DeltaSeconds) || DeltaSeconds <= 0.f) { return; }
	TStrongObjectPtr<UQuestObjective> KeepAlive(this);
	TGuardValue<bool> Guard(bTicking, true);
	OnTick(DeltaSeconds);
	if (bAcceptingReports && State == EQuestObjectiveState::Active && GetWorld()) { RefreshObjective(); }
}

void UQuestObjective::PostInitProperties()
{
	Super::PostInitProperties();
	if (!IsTemplate() && !ObjectiveId.IsValid()) { ObjectiveId = FGuid::NewGuid(); }
}

UWorld* UQuestObjective::GetWorld() const
{
	const UObject* Context = ExecutionContext.Get();
	return bExecutionInstance && Context ? Context->GetWorld() : nullptr;
}

FText UQuestObjective::GetDisplayLabel() const
{
	if (!DisplayName.IsEmpty()) { return DisplayName; }
#if WITH_EDITOR
	return GetClass()->GetDisplayNameText();
#else
	return FText::FromName(GetClass()->GetFName());
#endif
}

UQuestObjective* UQuestObjective::CreateExecutionInstance(UObject* Owner) const
{
	if (bExecutionInstance || !IsValid(Owner) || Owner->IsTemplate() || GetClass()->HasAnyClassFlags(CLASS_Abstract)) { return nullptr; }
	auto* Instance = DuplicateObject<UQuestObjective>(this, Owner, MakeUniqueObjectName(Owner, GetClass(), GetFName()));
	Instance->bExecutionInstance = true;
	Instance->bEvaluating = false;
	Instance->bTickRegistered = false;
	Instance->bTicking = false;
	Instance->bAcceptingReports = true;
	Instance->State = EQuestObjectiveState::Inactive;
	Instance->Progress = 0.f;
	Instance->ExecutionContext.Reset();
	Instance->OnProgressChanged.Clear();
	Instance->OnFinished.Clear();
	if (!Instance->ObjectiveId.IsValid()) { Instance->ObjectiveId = FGuid::NewGuid(); }
	return Instance;
}

bool UQuestObjective::ActivateObjective(UObject* ContextObject)
{
	if (!bExecutionInstance || !bAcceptingReports || State != EQuestObjectiveState::Inactive || (ContextObject && !IsValid(ContextObject)))
	{ return false; }
	TStrongObjectPtr<UQuestObjective> KeepAlive(this);
	ExecutionContext = ContextObject ? ContextObject : GetOuter();
	State = EQuestObjectiveState::Active;
	OnActivated();
	if (State == EQuestObjectiveState::Active) { RefreshObjective(); }
	if (bTickEnabled && bAcceptingReports && State == EQuestObjectiveState::Active)
	{
		bTickRegistered = true;
		SetTickableTickType(ETickableTickType::Conditional);
	}
	return true;
}

bool UQuestObjective::RefreshObjective()
{
	if (!bExecutionInstance || !bAcceptingReports || State != EQuestObjectiveState::Active || bEvaluating) { return false; }
	TStrongObjectPtr<UQuestObjective> KeepAlive(this);
	TGuardValue<bool> Guard(bEvaluating, true);
	const auto Result = EvaluateObjective();
	if (State != EQuestObjectiveState::Active) { return true; } // The override may have resolved or cancelled synchronously.
	if (Result == EQuestObjectiveEvaluation::Succeeded) { CompleteObjective(); }
	else if (Result == EQuestObjectiveEvaluation::Failed) { FailObjective(); }
	return true;
}

bool UQuestObjective::ReportProgress(float NewProgress)
{
	if (!bExecutionInstance || !bAcceptingReports || State != EQuestObjectiveState::Active || !FMath::IsFinite(NewProgress)) { return false; }
	NewProgress = FMath::Clamp(NewProgress, 0.f, 1.f);
	if (Progress == NewProgress) { return true; }
	TStrongObjectPtr<UQuestObjective> KeepAlive(this);
	Progress = NewProgress;
	OnProgressChanged.Broadcast(this, Progress);
	return true;
}

bool UQuestObjective::CompleteObjective() { return bAcceptingReports && Finish(EQuestObjectiveState::Succeeded); }
bool UQuestObjective::FailObjective() { return bAcceptingReports && Finish(EQuestObjectiveState::Failed); }
bool UQuestObjective::CancelObjective() { return Finish(EQuestObjectiveState::Cancelled); }

bool UQuestObjective::Finish(EQuestObjectiveState Result)
{
	if (!bExecutionInstance || State != EQuestObjectiveState::Active) { return false; }
	TStrongObjectPtr<UQuestObjective> KeepAlive(this);
	const bool bNotifyProgress = Result == EQuestObjectiveState::Succeeded && Progress != 1.f;
	State = Result;
	bTickRegistered = false;
	SetTickableTickType(ETickableTickType::Never);
	if (Result == EQuestObjectiveState::Succeeded) { Progress = 1.f; }
	OnDeactivated(Result);
	ExecutionContext.Reset();
	if (bNotifyProgress) { OnProgressChanged.Broadcast(this, Progress); }
	OnFinished.Broadcast(this, Result);
	OnProgressChanged.Clear();
	OnFinished.Clear();
	return true;
}
