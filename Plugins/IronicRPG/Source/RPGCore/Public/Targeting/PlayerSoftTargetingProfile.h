// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "Targeting/CombatTargetingProfile.h"
#include "PlayerSoftTargetingProfile.generated.h"

/** Player attention policy, independent of each ability's eligibility and movement limits. */
UCLASS(BlueprintType)
class RPGCORE_API UPlayerSoftTargetingProfile : public UCombatTargetingProfile
{
	GENERATED_BODY()
public:
	UPlayerSoftTargetingProfile();
	bool IsViewConfigurationValid() const;
public:
	// Circular screen radius in units of half the constrained view height.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0.01", ClampMax="2"))
	float AcquisitionScreenRadius = 0.55f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0.01", ClampMax="2"))
	float RetentionScreenRadius = 0.75f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0"))
	float ScreenCenterWeight = 4.0f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	bool bRequireCameraLineOfSight = true;
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	TEnumAsByte<ECollisionChannel> CameraLineOfSightChannel = ECC_Visibility;
	// Display grace only; ability acquisition always checks visibility again.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0", Units="s"))
	float ReleaseGraceTime = 0.15f;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta=(ClampMin="0.01", Units="s"))
	float UpdateInterval = 0.075f;
};
