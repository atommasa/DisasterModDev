// Copyright Ironic Studio. All Rights Reserved.
#include "StateTree/StateTreePartyCombatSignalCondition.h"
#include "PartyFollow/PartyCollaborationComponent.h"
#include "StateTreeExecutionContext.h"

bool FStateTreePartyCombatSignalCondition::TestCondition(FStateTreeExecutionContext& Context) const
{
	AActor* Actor = Context.GetInstanceData(*this).Actor;
	const UPartyCollaborationComponent* Awareness = IsValid(Actor) ? Actor->FindComponentByClass<UPartyCollaborationComponent>() : nullptr;
	ECombatSignalKind Kind;
	AActor* Member = nullptr;
	AActor* Hostile = nullptr;
	return Awareness && Awareness->TryGetCombatSignal(Kind, Member, Hostile);
}
