// Copyright Ironic Studio. All Rights Reserved.
#include "StateTree/StateTreeReturnToTerritoryTask.h"
#include "AI/CombatTerritoryComponent.h"
#include "Characters/CombatActorValidation.h"
#include "AIController.h"
#include "GameFramework/Pawn.h"
#include "StateTreeExecutionContext.h"
#include "Tasks/AITask_MoveTo.h"

FStateTreeReturnToTerritoryTask::FStateTreeReturnToTerritoryTask()
{
	bShouldCallTick = true;
	bShouldStateChangeOnReselect = false;
}

void FStateTreeReturnToTerritoryTask::CancelMove(FInstanceDataType& Data)
{
	if (Data.MoveTask && Data.MoveTask->GetState() != EGameplayTaskState::Finished) { Data.MoveTask->ExternalCancel(); }
	Data.MoveTask = nullptr;
}

EStateTreeRunStatus FStateTreeReturnToTerritoryTask::EnterState(
	FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	auto& Data = Context.GetInstanceData(*this);
	CancelMove(Data);
	Data.BoundPawn = IsValid(Data.AIController) ? Data.AIController->GetPawn() : nullptr;
	Data.RetryRemaining = 0.0f;
	return Update(Data, 0.0f);
}

EStateTreeRunStatus FStateTreeReturnToTerritoryTask::Tick(FStateTreeExecutionContext& Context, float DeltaTime) const
{
	return Update(Context.GetInstanceData(*this), DeltaTime);
}

void FStateTreeReturnToTerritoryTask::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	auto& Data = Context.GetInstanceData(*this);
	CancelMove(Data);
	Data.BoundPawn.Reset();
}

EStateTreeRunStatus FStateTreeReturnToTerritoryTask::Update(FInstanceDataType& Data, float DeltaTime)
{
	APawn* Pawn = Data.BoundPawn.Get();
	if (!IsValid(Data.AIController) || Data.AIController->GetPawn() != Pawn || !UE::IronicRPG::Combat::IsActorAvailable(Pawn))
	{
		CancelMove(Data);
		return EStateTreeRunStatus::Failed;
	}
	UCombatTerritoryComponent* Territory = UCombatTerritoryComponent::Find(Pawn);
	if (!Territory || !Territory->IsReturning()) { CancelMove(Data); return EStateTreeRunStatus::Failed; }
	if (Pawn->GetVelocity().SizeSquared() <= FMath::Square(5.0f) && Territory->CompleteReturn())
	{
		CancelMove(Data);
		return EStateTreeRunStatus::Succeeded;
	}
	if (Data.MoveTask && Data.MoveTask->GetState() != EGameplayTaskState::Finished) { return EStateTreeRunStatus::Running; }
	Data.RetryRemaining -= FMath::Max(0.0f, DeltaTime);
	if (Data.RetryRemaining > 0.0f) { return EStateTreeRunStatus::Running; }
	Data.RetryRemaining = 0.5f;
	CancelMove(Data);
	FAIMoveRequest Request;
	Request.SetGoalLocation(Territory->GetReturnLocation());
	Request.SetAcceptanceRadius(FMath::Max(1.0f, Territory->ReturnAcceptanceRadius * 0.5f));
	Request.SetReachTestIncludesAgentRadius(false).SetReachTestIncludesGoalRadius(false).SetAllowPartialPath(false);
	Request.SetNavigationFilter(Data.AIController->GetDefaultNavigationFilterClass());
	Data.MoveTask = UAITask::NewAITask<UAITask_MoveTo>(*Data.AIController, *Data.AIController, EAITaskPriority::High);
	if (Data.MoveTask) { Data.MoveTask->SetUp(Data.AIController, Request); Data.MoveTask->ReadyForActivation(); }
	return EStateTreeRunStatus::Running;
}

bool FStateTreeReturningToTerritoryCondition::TestCondition(FStateTreeExecutionContext& Context) const
{
	const UCombatTerritoryComponent* Territory = UCombatTerritoryComponent::Find(Context.GetInstanceData(*this).Actor);
	return Territory && Territory->IsReturning();
}
