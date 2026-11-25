// Copyright Ironic Studio. All Rights Reserved.
#include "StateTree/StateTreeCombatStateTask.h"
#include "Characters/Components/CombatComponent.h"
#include "StateTreeExecutionContext.h"

namespace
{
	EStateTreeRunStatus RequestCombatState(AActor* Actor, bool bEnter)
	{
		if (!IsValid(Actor) || Actor->IsActorBeingDestroyed() || !Actor->HasAuthority()) { return EStateTreeRunStatus::Failed; }
		UCombatComponent* Combat = Actor->FindComponentByClass<UCombatComponent>();
		if (!Combat || !Combat->IsRegistered()) { return EStateTreeRunStatus::Failed; }
		if (bEnter)
		{
			if (Combat->IsCharacterDead()) { return EStateTreeRunStatus::Failed; }
			Combat->RequestEnterCombat();
		}
		else { Combat->RequestExitCombat(); }
		return Combat->IsInCombat() == bEnter ? EStateTreeRunStatus::Succeeded : EStateTreeRunStatus::Failed;
	}
}

FStateTreeEnterCombatTask::FStateTreeEnterCombatTask()
{
	bShouldCallTick = false;
	bShouldStateChangeOnReselect = false;
}

EStateTreeRunStatus FStateTreeEnterCombatTask::EnterState(
	FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	return RequestCombatState(Context.GetInstanceData(*this).Actor, true);
}

FStateTreeExitCombatTask::FStateTreeExitCombatTask()
{
	bShouldCallTick = false;
	bShouldStateChangeOnReselect = false;
}

EStateTreeRunStatus FStateTreeExitCombatTask::EnterState(
	FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	return RequestCombatState(Context.GetInstanceData(*this).Actor, false);
}
