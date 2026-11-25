// Copyright Ironic Studio. All Rights Reserved.

#include "StateTree/StateTreeCombatStateCondition.h"

#include "Characters/Components/CombatComponent.h"
#include "StateTreeExecutionContext.h"

bool FStateTreeCombatStateCondition::TestCondition(FStateTreeExecutionContext& Context) const
{
	const AActor* Actor = Context.GetInstanceData(*this).Actor;
	const UCombatComponent* Combat = IsValid(Actor) ? Actor->FindComponentByClass<UCombatComponent>() : nullptr;
	return Combat && Combat->IsInCombat() == bExpectedInCombat;
}

#if WITH_EDITOR
FText FStateTreeCombatStateCondition::GetDescription(const FGuid& ID, FStateTreeDataView InstanceDataView, const IStateTreeBindingLookup& BindingLookup, EStateTreeNodeFormatting Formatting) const
{
	return bExpectedInCombat ? FText::FromString(TEXT("Is In Combat?")) : FText::FromString(TEXT("Not In Combat?"));
}
#endif // WITH_EDITOR