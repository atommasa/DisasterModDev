// Copyright Ironic Studio. All Rights Reserved.

#include "StateTree/StateTreePlayAnimationTask.h"
#include "Characters/BaseCharacter.h"
#include "StateTreeExecutionContext.h"

FStateTreePlayAnimationTask::FStateTreePlayAnimationTask()
{
	bShouldCallTick = true;
	bShouldStateChangeOnReselect = false;
}

EStateTreeRunStatus FStateTreePlayAnimationTask::EnterState(
	FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	ABaseCharacter* Character = Cast<ABaseCharacter>(Data.Actor);
	Data.RequestActor = Character;
	Data.Request = IsValid(Character) ? Character->RequestAnimMontageByTag(Data.AnimationTag) : nullptr;
	return Tick(Context, 0.f);
}

EStateTreeRunStatus FStateTreePlayAnimationTask::Tick(FStateTreeExecutionContext& Context, float DeltaTime) const
{
	const FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (!Data.Request || !Data.RequestActor.IsValid() || Data.RequestActor != Data.Actor) { return EStateTreeRunStatus::Failed; }
	if (!Data.Request->bFinished) { return EStateTreeRunStatus::Running; }
	return Data.Request->bSucceeded && !Data.Request->bCanceled ? EStateTreeRunStatus::Succeeded : EStateTreeRunStatus::Failed;
}

void FStateTreePlayAnimationTask::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	if (ABaseCharacter* Character = Cast<ABaseCharacter>(Data.RequestActor.Get())) { Character->CancelPendingAnimMontageRequest(Data.Request); }
	Data.Request.Reset();
	Data.RequestActor.Reset();
}
