// Copyright Ironic Studio. All Rights Reserved.
#include "Tests/StateTreeAITestTypes.h"
#include "StateTreeExecutionContext.h"
#include "Navigation/PathFollowingComponent.h"
#include "NavigationData.h"

// Reflected helper types are compiled in non-editor targets too; keep their virtual definitions available.
FPathFollowingRequestResult AStateTreeAIMoveProbeController::MoveTo(const FAIMoveRequest& MoveRequest, FNavPathSharedPtr* OutPath)
{
	FPathFollowingRequestResult Result;
	++MoveRequestCount;
	if (bRejectMove) { return Result; }
	Result.Code = EPathFollowingRequestResult::RequestSuccessful;
	if (bUsePathFollowing)
	{
		const TArray<FVector> Points = { GetPawn()->GetNavAgentLocation(), MoveRequest.GetDestination() };
		FNavPathSharedPtr Path = MakeShared<FNavigationPath, ESPMode::ThreadSafe>(Points);
		if (OutPath) { *OutPath = Path; }
		Result.MoveId = GetPathFollowingComponent()->RequestMove(MoveRequest, Path);
		if (!Result.MoveId.IsValid()) { Result.Code = EPathFollowingRequestResult::Failed; }
	}
	else
	{
		Result.MoveId = FAIRequestID(MoveRequestCount);
	}
	return Result;
}

EStateTreeRunStatus FStateTreeAITestTargetSourceTask::EnterState(
	FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	return Tick(Context, 0.0f);
}

EStateTreeRunStatus FStateTreeAITestTargetSourceTask::Tick(FStateTreeExecutionContext& Context, float DeltaTime) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	const AStateTreeAIMoveProbeController* Controller = Cast<AStateTreeAIMoveProbeController>(Data.AIController);
	Data.Target = Controller ? Controller->DesiredTarget : FPartyFollowTarget();
	return Controller ? EStateTreeRunStatus::Running : EStateTreeRunStatus::Failed;
}

