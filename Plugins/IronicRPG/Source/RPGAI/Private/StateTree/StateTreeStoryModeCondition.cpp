// Copyright Ironic Studio. All Rights Reserved.
#include "StateTree/StateTreeStoryModeCondition.h"

#include "Controllers/RPGAIController.h"
#include "GameFramework/Pawn.h"
#include "StateTreeExecutionContext.h"

bool FStateTreeStoryModeCondition::TestCondition(FStateTreeExecutionContext& Context) const
{
	const FInstanceDataType& Data = Context.GetInstanceData(*this);
	const APawn* Pawn = Cast<APawn>(Data.Actor);
	const auto* Controller = Cast<ARPGAIController>(Pawn ? Pawn->GetController() : Data.Actor.Get());
	return IsValid(Controller) && Controller->IsStoryModeRequested() == Data.bExpectedRequested;
}
