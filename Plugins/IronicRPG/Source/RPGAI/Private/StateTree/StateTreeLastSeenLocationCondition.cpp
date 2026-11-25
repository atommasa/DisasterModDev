// Copyright Ironic Studio. All Rights Reserved.

#include "StateTree/StateTreeLastSeenLocationCondition.h"

#include "Controllers/RPGAIController.h"
#include "StateTreeExecutionContext.h"

bool FStateTreeLastSeenLocationCondition::TestCondition(FStateTreeExecutionContext& Context) const
{
	const ARPGAIController* Controller = Cast<ARPGAIController>(Context.GetInstanceData(*this).AIController);
	FVector Location;
	return Controller && Controller->TryGetFreshLastSeenLocation(Location);
}

#if WITH_EDITOR
FText FStateTreeLastSeenLocationCondition::GetDescription(const FGuid& ID, FStateTreeDataView InstanceDataView, const IStateTreeBindingLookup& BindingLookup, EStateTreeNodeFormatting Formatting) const
{
	return FText::FromString(TEXT("Has Fresh Last Seen Location?"));
}
#endif // WITH_EDITOR
