// Copyright Ironic Studio. All Rights Reserved.
#include "StateTree/StateTreeExecuteAbilityTask.h"
#include "StateTree/AbilityUseExecution.h"
#include "StateTreeExecutionContext.h"

namespace
{
	void CopyResult(FStateTreeExecuteAbilityInstanceData& Data)
	{
		Data.ResolvedTarget = Data.Execution->Target.Get();
		Data.FailureReason = Data.Execution->GetFailure();
		Data.Phase = Data.Execution->Status != EStateTreeRunStatus::Running ? EAbilityUsePhase::Completed
			: Data.Execution->State.Phase == EMeleeAttackPhase::Execute ? EAbilityUsePhase::Executing : EAbilityUsePhase::Preparing;
	}
}
FStateTreeExecuteAbilityTask::FStateTreeExecuteAbilityTask()
{
	bShouldStateChangeOnReselect = false;
	bShouldCopyBoundPropertiesOnExitState = false;
}
EStateTreeRunStatus FStateTreeExecuteAbilityTask::EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	auto& Data = Context.GetInstanceData(*this);
	if (Data.Execution) { Data.Execution->Cancel(); }
	auto Execution = MakeShared<FAbilityUseExecution>();
	Data.Execution = Execution;
	const auto Status = Execution->Begin(Data.AIController, Data.AbilityId, Data.Target);
	CopyResult(Data);
	return Status;
}
EStateTreeRunStatus FStateTreeExecuteAbilityTask::Tick(FStateTreeExecutionContext& Context, float DeltaTime) const
{
	auto& Data = Context.GetInstanceData(*this);
	if (!Data.Execution) { Data.FailureReason = EAbilityUseFailure::InvalidContext; return EStateTreeRunStatus::Failed; }
	auto Execution = Data.Execution;
	if (Data.AIController.Get() != Execution->Controller.Get() || Data.AbilityId != Execution->Id)
	{
		Execution->Cancel();
		Data.FailureReason = EAbilityUseFailure::TargetChanged;
		Data.Phase = EAbilityUsePhase::Completed;
		return EStateTreeRunStatus::Failed;
	}
	const auto Status = Execution->Tick(DeltaTime);
	CopyResult(Data);
	return Status;
}
void FStateTreeExecuteAbilityTask::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	auto& Data = Context.GetInstanceData(*this);
	if (Data.Execution) { Data.Execution->Cancel(); Data.Execution.Reset(); }
}
