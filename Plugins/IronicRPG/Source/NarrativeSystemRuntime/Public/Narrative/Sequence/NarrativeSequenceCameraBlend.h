// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "Camera/PlayerCameraManager.h"
#include "Engine/AssetUserData.h"
#include "NarrativeSequenceCameraBlend.generated.h"

// The exit transition shared by all Dialogue nodes that play this Level Sequence.
UCLASS(meta=(DisplayName="Dialogue Camera Blend Out"))
class NARRATIVESYSTEMRUNTIME_API UNarrativeSequenceCameraBlend : public UAssetUserData
{
	GENERATED_BODY()

public:
	FViewTargetTransitionParams GetTransitionParams() const;

public:
	// A zero duration cuts directly to the exit target.
	UPROPERTY(EditAnywhere, Category="Camera Blend Out", meta=(ClampMin="0", Units="s"))
	float Duration = 0.0f;

	UPROPERTY(EditAnywhere, Category="Camera Blend Out", meta=(EditCondition="Duration > 0", EditConditionHides, InvalidEnumValues="VTBlend_PreBlended,VTBlend_MAX"))
	TEnumAsByte<EViewTargetBlendFunction> BlendCurve = VTBlend_Cubic;

	UPROPERTY(EditAnywhere, Category="Camera Blend Out", meta=(ClampMin="0.01", EditCondition="Duration > 0 && (BlendCurve == EViewTargetBlendFunction::VTBlend_EaseIn || BlendCurve == EViewTargetBlendFunction::VTBlend_EaseOut || BlendCurve == EViewTargetBlendFunction::VTBlend_EaseInOut)", EditConditionHides))
	float BlendExponent = 2.0f;
};
