// Copyright Ironic Studio. All Rights Reserved.

#include "StateTree/StateTreeGetLastSeenLocationTask.h"

#include "Controllers/RPGAIController.h"
#include "StateTreeExecutionContext.h"

FStateTreeGetLastSeenLocationTask::FStateTreeGetLastSeenLocationTask()
{
	bShouldCallTick = false;
	bShouldStateChangeOnReselect = false;
	bShouldCopyBoundPropertiesOnExitState = false;
}

EStateTreeRunStatus FStateTreeGetLastSeenLocationTask::EnterState(
	FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	Data.Destination = FVector::ZeroVector;
	const ARPGAIController* Controller = Cast<ARPGAIController>(Data.AIController);
	return Controller && Controller->TryGetFreshLastSeenLocation(Data.Destination)
		? EStateTreeRunStatus::Running : EStateTreeRunStatus::Failed;
}

void FStateTreeGetLastSeenLocationTask::ExitState(
	FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	Context.GetInstanceData(*this).Destination = FVector::ZeroVector;
}
