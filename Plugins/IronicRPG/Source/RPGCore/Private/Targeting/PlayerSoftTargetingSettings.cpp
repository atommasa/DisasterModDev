// Copyright Ironic Studio. All Rights Reserved.
#include "Targeting/CombatTargetingTypes.h"

bool FPlayerSoftTargetingSettings::IsConfigurationValid() const
{
	const auto ValidWeight = [](float Value) { return FMath::IsFinite(Value) && Value >= 0.0f; };
	return ValidWeight(ScreenCenterWeight) && ValidWeight(DistanceWeight)
		&& (!bUseActorFacing || ValidWeight(ActorFacingWeight))
		&& (!bUseMoveInputBias || (ValidWeight(MoveDirectionWeight) && FMath::IsFinite(MoveDirectionDistanceScale) && MoveDirectionDistanceScale > 0.0f
			&& FMath::IsFinite(InputDeadZone) && InputDeadZone >= 0.0f && InputDeadZone < 1.0f))
		&& (!bPreferCameraLineOfSight || (ValidWeight(CameraVisibilityWeight)
			&& CameraLineOfSightChannel >= ECC_WorldStatic && CameraLineOfSightChannel < ECC_MAX))
		&& FMath::IsFinite(UpdateInterval) && UpdateInterval >= 0.01f;
}
