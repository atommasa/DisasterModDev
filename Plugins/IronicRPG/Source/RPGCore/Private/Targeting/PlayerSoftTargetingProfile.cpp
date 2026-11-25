// Copyright Ironic Studio. All Rights Reserved.
#include "Targeting/PlayerSoftTargetingProfile.h"

UPlayerSoftTargetingProfile::UPlayerSoftTargetingProfile()
{
	AcquisitionRange = 600.0f;
	MaxHeightDifference = 300.0f;
	HalfAngle = 180.0f;
	bRequireLineOfSight = false;
}

bool UPlayerSoftTargetingProfile::IsViewConfigurationValid() const
{
	return IsConfigurationValid() && FMath::IsFinite(AcquisitionScreenRadius) && AcquisitionScreenRadius > 0.0f
		&& FMath::IsFinite(RetentionScreenRadius) && RetentionScreenRadius >= AcquisitionScreenRadius
		&& FMath::IsFinite(ScreenCenterWeight) && ScreenCenterWeight >= 0.0f
		&& FMath::IsFinite(ScreenCenterWeight + DistanceWeight) && ScreenCenterWeight + DistanceWeight > 0.0f
		&& FMath::IsFinite(ReleaseGraceTime) && ReleaseGraceTime >= 0.0f
		&& FMath::IsFinite(UpdateInterval) && UpdateInterval >= 0.01f
		&& CameraLineOfSightChannel >= ECC_WorldStatic && CameraLineOfSightChannel < ECC_MAX;
}

