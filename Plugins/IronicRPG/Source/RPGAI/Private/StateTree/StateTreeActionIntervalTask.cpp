// Copyright Ironic Studio. All Rights Reserved.
#include "StateTree/StateTreeActionIntervalTask.h"
#include "Subsystems/ActionIntervalSubsystem.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "StateTreeExecutionContext.h"

namespace
{
	UActionIntervalSubsystem* GetIntervals(FStateTreeExecutionContext& Context, AActor* Actor, FGameplayTag Tag)
	{
		UWorld* World = Context.GetWorld();
		return World && IsValid(Actor) && !Actor->IsActorBeingDestroyed() && Actor->GetWorld() == World && Tag.IsValid()
			? World->GetSubsystem<UActionIntervalSubsystem>() : nullptr;
	}
}

FStateTreeStartActionIntervalTask::FStateTreeStartActionIntervalTask()
{
	bShouldCallTick = false;
	bShouldStateChangeOnReselect = false;
	bShouldCopyBoundPropertiesOnExitState = false;
}

EStateTreeRunStatus FStateTreeStartActionIntervalTask::EnterState(
	FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	Data.bStarted = false;
	Data.RemainingTime = 0.0f;
	UActionIntervalSubsystem* Intervals = GetIntervals(Context, Data.Actor, Data.IntervalTag);
	if (!Intervals) { return EStateTreeRunStatus::Failed; }
	Data.bStarted = Intervals->TryStartInterval(Data.Actor, Data.IntervalTag, Data.MinInterval, Data.MaxInterval);
	Data.RemainingTime = Intervals->GetIntervalRemainingTime(Data.Actor, Data.IntervalTag);
	return Data.bStarted ? EStateTreeRunStatus::Succeeded : EStateTreeRunStatus::Failed;
}

bool FStateTreeActionIntervalCondition::TestCondition(FStateTreeExecutionContext& Context) const
{
	const FInstanceDataType& Data = Context.GetInstanceData(*this);
	const UActionIntervalSubsystem* Intervals = GetIntervals(Context, Data.Actor, Data.IntervalTag);
	return Intervals && Intervals->IsIntervalReady(Data.Actor, Data.IntervalTag) == Data.bExpectedReady;
}
