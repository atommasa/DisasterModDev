// Copyright Ironic Studio. All Rights Reserved.
#include "Controllers/RPGAIController.h"
FAbilityTargetContext ARPGAIController::SelectAbilityTarget_Implementation(const FAbilityTargetSelectionContext& Context) const
{
	FAbilityTargetContext Result;
	if (Context.Candidates.Contains(Context.EngagementTarget) && Context.EngagementTarget)
	{
		Result.Mode = EAbilityTargetMode::Actor;
		Result.Actor = Context.EngagementTarget;
	}
	else if (!Context.Candidates.IsEmpty())
	{
		Result.Mode = EAbilityTargetMode::Actor;
		Result.Actor = Context.Candidates[0];
	}
	return Result;
}
