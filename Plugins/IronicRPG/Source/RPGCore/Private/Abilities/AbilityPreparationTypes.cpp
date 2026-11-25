// Copyright Ironic Studio. All Rights Reserved.
#include "Abilities/AbilityPreparationTypes.h"
bool FAbilityPreparationSettings::IsConfigurationValid() const
{
	if (!FMath::IsFinite(ExecutionTimeout) || ExecutionTimeout < 0.1f) { return false; }
	if (Strategy == EAbilityPreparationStrategy::Immediate) { return true; }
	return Strategy == EAbilityPreparationStrategy::Melee && FMath::IsFinite(ApproachSpeed) && ApproachSpeed > 0.0f
		&& FMath::IsFinite(ApproachTimeout) && ApproachTimeout >= 0.1f
		&& FMath::IsFinite(MoveUpdateInterval) && MoveUpdateInterval >= 0.05f
		&& FMath::IsFinite(FacingTolerance) && FacingTolerance >= 0.0f && FacingTolerance <= 90.0f
		&& FMath::IsFinite(SlotPadding) && SlotPadding >= 0.0f;
}
