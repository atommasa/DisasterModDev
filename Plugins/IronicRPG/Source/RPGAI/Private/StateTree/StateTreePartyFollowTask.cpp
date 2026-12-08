// Copyright Ironic Studio. All Rights Reserved.
#include "StateTree/StateTreePartyFollowTask.h"

#include "AIController.h"
#include "StateTreeExecutionContext.h"
#include "Tasks/AITask_MoveTo.h"
#include "NavigationData.h"
#include "GameFramework/PawnMovementComponent.h"

FStateTreePartyFollowTask::FStateTreePartyFollowTask()
{
	bShouldStateChangeOnReselect = false;
	bShouldCopyBoundPropertiesOnExitState = false;
}

void FStateTreePartyFollowTask::CancelMove(FInstanceDataType& Data)
{
	if (Data.MoveTask && Data.MoveTask->GetState() != EGameplayTaskState::Finished)
	{
		Data.MoveTask->ExternalCancel();
	}
	Data.MoveTask = nullptr;
	Data.TimeUntilRepath = 0.0f;
}

EStateTreeRunStatus FStateTreePartyFollowTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	CancelMove(Data);
	Data.TargetLeader.Reset();
	Data.TargetConfigurationRevision = 0;
	Data.LastRequestedMode = EPartyFollowTargetMode::Hold;
	Data.bWasAtFollowLocation = false;
	Data.TimeSinceRepath = 0.0f;
	Data.TimeWithoutNavigation = 0.0f;
	Data.TimeUntilMoveRetry = 0.0f;
	const EStateTreeRunStatus Status = UpdateMove(Data);
	UpdateArrival(Context, Data, Status);
	return Status;
}

EStateTreeRunStatus FStateTreePartyFollowTask::Tick(FStateTreeExecutionContext& Context, float DeltaTime) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	Data.TimeUntilRepath = FMath::Max(0.0f, Data.TimeUntilRepath - DeltaTime);
	Data.TimeSinceRepath += DeltaTime;
	Data.TimeUntilMoveRetry = FMath::Max(0.0f, Data.TimeUntilMoveRetry - DeltaTime);
	Data.TimeWithoutNavigation = Data.Target.Mode == EPartyFollowTargetMode::RetryNavigation ? Data.TimeWithoutNavigation + DeltaTime : 0.0f;
	const EStateTreeRunStatus Status = UpdateMove(Data);
	UpdateArrival(Context, Data, Status);
	return Status;
}

EStateTreeRunStatus FStateTreePartyFollowTask::UpdateMove(FInstanceDataType& Data)
{
	APawn* Pawn = IsValid(Data.AIController) ? Data.AIController->GetPawn() : nullptr;
	if (!Pawn || !Data.AIController->GetPathFollowingComponent())
	{
		CancelMove(Data);
		return EStateTreeRunStatus::Failed;
	}
	if (Data.TargetLeader != Data.Target.LeaderActor || Data.TargetConfigurationRevision != Data.Target.ConfigurationRevision)
	{
		CancelMove(Data);
		Data.TimeWithoutNavigation = 0.0f;
		Data.TimeUntilMoveRetry = 0.0f;
		Data.LastRequestedMode = EPartyFollowTargetMode::Hold;
		Data.bWasAtFollowLocation = false;
		Data.TargetLeader = Data.Target.LeaderActor;
		Data.TargetConfigurationRevision = Data.Target.ConfigurationRevision;
	}
	if (Data.Target.bIsValid && Data.Target.Mode == EPartyFollowTargetMode::RetryNavigation)
	{
		const UPathFollowingComponent* PathFollowing = Data.AIController->GetPathFollowingComponent();
		if (Data.MoveTask && Data.MoveTask->GetState() == EGameplayTaskState::Finished)
		{
			Data.MoveTask = nullptr;
		}
		if (!PathFollowing->IsCurrentSegmentNavigationLink() &&
			(Data.TimeWithoutNavigation >= Data.NavigationGracePeriod || !PathFollowing->HasValidPath()))
		{
			CancelMove(Data);
		}
		return EStateTreeRunStatus::Running;
	}
	if (!Data.Target.bIsValid || Data.Target.Mode == EPartyFollowTargetMode::Hold)
	{
		CancelMove(Data);
		Data.TimeUntilMoveRetry = 0.0f;
		Data.LastRequestedMode = EPartyFollowTargetMode::Hold;
		return EStateTreeRunStatus::Running;
	}
	if (Data.Target.Location.ContainsNaN())
	{
		CancelMove(Data);
		return EStateTreeRunStatus::Failed;
	}
	if (Data.MoveTask && Data.MoveTask->GetState() == EGameplayTaskState::Finished)
	{
		const bool bSucceeded = Data.MoveTask->WasMoveSuccessful();
		Data.MoveTask = nullptr;
		if (!bSucceeded)
		{
			Data.TimeUntilMoveRetry = FMath::Max(0.1f, Data.MinRepathInterval);
		}
	}
	const bool bAvoiding = Data.Target.Mode == EPartyFollowTargetMode::Avoid;
	const bool bChangingMode = Data.Target.Mode != Data.LastRequestedMode;
	if (Data.TimeUntilMoveRetry > 0.0f && !(bAvoiding && bChangingMode)) { return EStateTreeRunStatus::Running; }
	const float Radius = FMath::Max(1.0f, bAvoiding ? Data.AvoidanceAcceptanceRadius : Data.AcceptanceRadius);
	if (!Data.MoveTask && FVector::DistSquared(Pawn->GetNavAgentLocation(), Data.Target.Location) <= FMath::Square(Radius))
	{
		return EStateTreeRunStatus::Running;
	}
	if (Data.MoveTask)
	{
		const UPathFollowingComponent* PathFollowing = Data.AIController->GetPathFollowingComponent();
		if (PathFollowing->IsCurrentSegmentNavigationLink()) { return EStateTreeRunStatus::Running; }
		const FVector OldGoal = Data.MoveTask->GetMoveRequestRef().GetDestination();
		const float GoalDeltaSquared = FVector::DistSquared(OldGoal, Data.Target.Location);
		const bool bNormalRepath = Data.TimeUntilRepath <= 0.0f && GoalDeltaSquared >= FMath::Square(FMath::Max(1.0f, Data.RepathDistance));
		const bool bCanRepathSoon = Data.TimeSinceRepath >= FMath::Max(0.01f, Data.NearGoalRepathInterval) &&
			GoalDeltaSquared >= FMath::Square(FMath::Max(1.0f, Data.NearGoalRepathDistance));
		const FNavPathSharedPtr Path = PathFollowing->GetPath();
		bool bEarlyRepath = bAvoiding && bCanRepathSoon;
		if (!bAvoiding && bCanRepathSoon && Path.IsValid() && Path->IsValid())
		{
			const FVector AgentLocation = Pawn->GetNavAgentLocation();
			const float RemainingLength = Path->GetLengthFromPosition(AgentLocation, PathFollowing->GetNextPathIndex());
			const float LookAheadDistance = Radius + FMath::Max(60.0f, Pawn->GetVelocity().Size2D() * Data.RepathLookAheadTime);
			const bool bGoalMovingAway = FVector::Dist2D(AgentLocation, Data.Target.Location) > FVector::Dist2D(AgentLocation, OldGoal) + 10.0f;
			bEarlyRepath = RemainingLength <= LookAheadDistance && bGoalMovingAway;
		}
		if (!bChangingMode && !bNormalRepath && !bEarlyRepath) { return EStateTreeRunStatus::Running; }
	}
	FAIMoveRequest Request;
	Request.SetGoalLocation(Data.Target.Location);
	Request.SetAcceptanceRadius(Radius).SetUsePathfinding(true).SetAllowPartialPath(false);
	Request.SetProjectGoalLocation(false).SetReachTestIncludesAgentRadius(false).SetReachTestIncludesGoalRadius(false);
	Request.SetNavigationFilter(Data.AIController->GetDefaultNavigationFilterClass());
	if (!Data.MoveTask)
	{
		Data.MoveTask = UAITask::NewAITask<UAITask_MoveTo>(*Data.AIController, *Data.AIController, EAITaskPriority::High);
	}
	if (!Data.MoveTask)
	{
		return EStateTreeRunStatus::Failed;
	}
	Data.LastRequestedMode = Data.Target.Mode;
	Data.TimeUntilMoveRetry = 0.0f;
	Data.MoveTask->SetUp(Data.AIController, Request);
	if (Data.MoveTask->IsActive())
	{
		Data.MoveTask->ConditionalPerformMove();
	}
	else
	{
		Data.MoveTask->ReadyForActivation();
	}
	Data.TimeSinceRepath = 0.0f;
	Data.TimeUntilRepath = FMath::Max(0.0f, Data.MinRepathInterval);
	if (Data.MoveTask->GetState() == EGameplayTaskState::Finished && !Data.MoveTask->WasMoveSuccessful())
	{
		CancelMove(Data);
		Data.TimeUntilMoveRetry = FMath::Max(0.1f, Data.MinRepathInterval);
	}
	return EStateTreeRunStatus::Running;
}

void FStateTreePartyFollowTask::UpdateArrival(FStateTreeExecutionContext& Context, FInstanceDataType& Data, EStateTreeRunStatus Status)
{
	const APawn* Pawn = IsValid(Data.AIController) ? Data.AIController->GetPawn() : nullptr;
	const UPathFollowingComponent* PathFollowing = Pawn ? Data.AIController->GetPathFollowingComponent() : nullptr;
	const UPawnMovementComponent* Movement = Pawn ? Pawn->GetMovementComponent() : nullptr;
	const bool bResolvedMove = Data.Target.Mode == EPartyFollowTargetMode::Move;
	const bool bAcceptedRest = Data.Target.Mode == EPartyFollowTargetMode::Hold && Data.Target.bIsInRestArea;
	bool bAtFollowLocation = false;
	if (Status == EStateTreeRunStatus::Running && Pawn && PathFollowing && Data.Target.bIsValid &&
		!Data.Target.Location.ContainsNaN() && !PathFollowing->IsCurrentSegmentNavigationLink() &&
		(!Movement || !Movement->IsFalling()) && (bResolvedMove || bAcceptedRest))
	{
		const bool bInRange = bAcceptedRest ||
			FVector::DistSquared(Pawn->GetNavAgentLocation(), Data.Target.Location) <= FMath::Square(FMath::Max(1.0f, Data.AcceptanceRadius));
		bAtFollowLocation = bInRange && Pawn->GetVelocity().SizeSquared() <= FMath::Square(FMath::Max(0.0f, Data.ArrivalSpeedThreshold));
	}

	const bool bNotify = bAtFollowLocation && !Data.bWasAtFollowLocation;
	Data.bWasAtFollowLocation = bAtFollowLocation;
	if (bNotify) { Context.BroadcastDelegate(Data.OnArrived); }
}

void FStateTreePartyFollowTask::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	CancelMove(Data);
	Data.bWasAtFollowLocation = false;
}
