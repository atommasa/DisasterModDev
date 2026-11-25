// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "Nodes/NarrativeNodeInfo.h"
#include "Narrative/DialogueCameraTypes.h"
#include "NarrativeSetCameraNodeInfo.generated.h"

// Applies an explicit shot, then continues without waiting for camera blending.
UCLASS()
class NARRATIVESYSTEMRUNTIME_API UNarrativeSetCameraNodeInfo : public UNarrativeNodeInfo
{
	GENERATED_BODY()

public:
	UNarrativeSetCameraNodeInfo()
	{
		CameraShot.Mode = EDialogueCameraMode::SceneCamera;
		CameraShot.Target = EDialogueCameraTarget::Player;
	}

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Camera")
	FDialogueCameraShot CameraShot;
};
