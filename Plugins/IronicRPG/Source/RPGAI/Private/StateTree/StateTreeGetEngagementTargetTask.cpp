// Copyright Ironic Studio. All Rights Reserved.

#include "StateTree/StateTreeGetEngagementTargetTask.h"

#include "Controllers/RPGAIController.h"
#include "Characters/CombatActorValidation.h"
#include "StateTreeExecutionContext.h"

FStateTreeGetEngagementTargetTask::FStateTreeGetEngagementTargetTask()
{
	bShouldStateChangeOnReselect = false;
	bShouldCopyBoundPropertiesOnExitState = false;
}

EStateTreeRunStatus FStateTreeGetEngagementTargetTask::EnterState(
	FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	return UpdateTarget(Context.GetInstanceData(*this));
}

EStateTreeRunStatus FStateTreeGetEngagementTargetTask::Tick(FStateTreeExecutionContext& Context, float DeltaTime) const
{
	return UpdateTarget(Context.GetInstanceData(*this));
}

EStateTreeRunStatus FStateTreeGetEngagementTargetTask::UpdateTarget(FInstanceDataType& Data)
{
	const ARPGAIController* Controller = Cast<ARPGAIController>(Data.AIController);
	Data.TargetActor = Controller && UE::IronicRPG::Combat::IsActorAvailable(Controller->CurrentEngagementTarget)
		? Controller->CurrentEngagementTarget.Get() : nullptr;
	return Data.TargetActor ? EStateTreeRunStatus::Running : EStateTreeRunStatus::Failed;
}

void FStateTreeGetEngagementTargetTask::ExitState(
	FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	Context.GetInstanceData(*this).TargetActor = nullptr;
}

