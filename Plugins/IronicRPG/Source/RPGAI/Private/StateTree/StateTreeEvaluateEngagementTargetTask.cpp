// Copyright Ironic Studio. All Rights Reserved.
#include "StateTree/StateTreeEvaluateEngagementTargetTask.h"
#include "Characters/CombatActorValidation.h"
#include "Controllers/RPGAIController.h"
#include "StateTreeExecutionContext.h"

FStateTreeEvaluateEngagementTargetTask::FStateTreeEvaluateEngagementTargetTask()
{
	bShouldCallTick = false;
	bShouldCopyBoundPropertiesOnExitState = false;
}

EStateTreeRunStatus FStateTreeEvaluateEngagementTargetTask::EnterState(
	FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	Data.TargetActor = nullptr;
	ARPGAIController* Controller = Cast<ARPGAIController>(Data.AIController);
	if (!IsValid(Controller) || !Controller->HasAuthority()
		|| !UE::IronicRPG::Combat::IsActorAvailable(Controller->GetPawn())) { return EStateTreeRunStatus::Failed; }
	APawn* Observer = Controller->GetPawn();
	Controller->RefreshEngagementTarget();
	if (Controller->GetPawn() != Observer) { return EStateTreeRunStatus::Failed; }
	Data.TargetActor = UE::IronicRPG::Combat::IsActorAvailable(Controller->CurrentEngagementTarget)
		? Controller->CurrentEngagementTarget.Get() : nullptr;
	return Data.TargetActor ? EStateTreeRunStatus::Succeeded : EStateTreeRunStatus::Failed;
}
