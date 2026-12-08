// Copyright Ironic Studio. All Rights Reserved.
#include "StateTree/StateTreeFindFollowLocationTask.h"

#include "AIController.h"
#include "StateTreeExecutionContext.h"

FStateTreeFindFollowLocationTask::FStateTreeFindFollowLocationTask()
{
	bShouldStateChangeOnReselect = false;
	bShouldCopyBoundPropertiesOnExitState = false;
}

EStateTreeRunStatus FStateTreeFindFollowLocationTask::EnterState(
	FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	APawn* Pawn = IsValid(Data.AIController) ? Data.AIController->GetPawn() : nullptr;
	Data.FollowComponent = Pawn ? Pawn->FindComponentByClass<UPartyCollaborationComponent>() : nullptr;
	if (Data.FollowComponent) { Data.FollowComponent->SetStateTreeFollowActive(true); }
	Data.TimeUntilUpdate = 0.0f;
	Data.Target = {};
	return UpdateTarget(Data);
}

EStateTreeRunStatus FStateTreeFindFollowLocationTask::Tick(FStateTreeExecutionContext& Context, float DeltaTime) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (IsValid(Data.FollowComponent) && (Data.FollowComponent->IsFollowLeaderMoving() || Data.FollowComponent->IsNearFollowPlayer() ||
		Data.Target.Mode == EPartyFollowTargetMode::RetryNavigation))
	{
		Data.TimeUntilUpdate = FMath::Min(Data.TimeUntilUpdate, FMath::Max(0.01f, Data.MovingUpdateInterval));
	}
	Data.TimeUntilUpdate -= DeltaTime;
	return Data.TimeUntilUpdate > 0.0f ? EStateTreeRunStatus::Running : UpdateTarget(Data);
}

EStateTreeRunStatus FStateTreeFindFollowLocationTask::UpdateTarget(FInstanceDataType& Data)
{
	Data.TimeUntilUpdate = FMath::Max(0.01f, Data.UpdateInterval);
	APawn* Pawn = IsValid(Data.AIController) ? Data.AIController->GetPawn() : nullptr;
	if (!Pawn || !IsValid(Data.FollowComponent) || Data.FollowComponent->GetOwner() != Pawn)
	{
		if (IsValid(Data.FollowComponent)) { Data.FollowComponent->SetStateTreeFollowActive(false); }
		Data.Target = {};
		return EStateTreeRunStatus::Failed;
	}
	if (Data.FollowComponent->GetFollowRole() != EPartyFollowRole::Follower)
	{
		Data.Target = {};
		return EStateTreeRunStatus::Running;
	}
	if (!Data.FollowComponent->GetFollowTarget(Data.Target) || !Data.Target.bIsValid || Data.Target.Location.ContainsNaN())
	{
		Data.FollowComponent->SetStateTreeFollowActive(false);
		Data.Target = {};
		return EStateTreeRunStatus::Failed;
	}
	if (Data.FollowComponent->IsFollowLeaderMoving() || Data.FollowComponent->IsNearFollowPlayer() ||
		Data.Target.Mode == EPartyFollowTargetMode::RetryNavigation)
	{
		Data.TimeUntilUpdate = FMath::Min(Data.TimeUntilUpdate, FMath::Max(0.01f, Data.MovingUpdateInterval));
	}
	return EStateTreeRunStatus::Running;
}

void FStateTreeFindFollowLocationTask::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (IsValid(Data.FollowComponent)) { Data.FollowComponent->SetStateTreeFollowActive(false); }
	Data.FollowComponent = nullptr;
	Data.Target = {};
}
