// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "DialogueCameraTypes.generated.h"

UENUM(BlueprintType)
enum class EDialogueCameraMode : uint8
{
	Default,
	KeepCurrent,
	SceneCamera,
	Actor
};

UENUM(BlueprintType)
enum class EDialogueCameraTarget : uint8
{
	CurrentSpeaker,
	Player,
	Speaker
};

USTRUCT(BlueprintType)
struct NARRATIVESYSTEMRUNTIME_API FDialogueCameraShot
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Camera")
	EDialogueCameraMode Mode = EDialogueCameraMode::Default;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Camera", meta=(EditCondition="Mode == EDialogueCameraMode::SceneCamera", EditConditionHides))
	FGameplayTag CameraTag;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Camera", meta=(EditCondition="Mode == EDialogueCameraMode::Actor", EditConditionHides))
	EDialogueCameraTarget Target = EDialogueCameraTarget::CurrentSpeaker;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Camera", meta=(EditCondition="Mode == EDialogueCameraMode::Actor && Target == EDialogueCameraTarget::Speaker", EditConditionHides))
	FGuid SpeakerGuid;

	// Offsets use the target's yaw. Positive X places the camera in front of the actor.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Camera", meta=(EditCondition="Mode == EDialogueCameraMode::Actor", EditConditionHides))
	FVector CameraOffset = FVector(180.0f, 60.0f, 20.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Camera", meta=(EditCondition="Mode == EDialogueCameraMode::Actor", EditConditionHides))
	FVector LookAtOffset = FVector::ZeroVector;

	// Missing sockets fall back to the upper portion of the actor bounds.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Camera", meta=(EditCondition="Mode == EDialogueCameraMode::Actor", EditConditionHides))
	FName LookAtSocket;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Camera", meta=(ClampMin="5", ClampMax="170", EditCondition="Mode == EDialogueCameraMode::Actor", EditConditionHides))
	float FieldOfView = 60.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Camera", meta=(EditCondition="Mode == EDialogueCameraMode::Actor", EditConditionHides))
	bool bTrackActor = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Camera", meta=(EditCondition="Mode == EDialogueCameraMode::SceneCamera || Mode == EDialogueCameraMode::Actor", EditConditionHides))
	bool bUseBlend = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Camera", meta=(EditCondition="bUseBlend && (Mode == EDialogueCameraMode::SceneCamera || Mode == EDialogueCameraMode::Actor)", EditConditionHides))
	bool bOverrideBlendTime = false;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Camera", meta=(ClampMin="0", EditCondition="bUseBlend && bOverrideBlendTime && (Mode == EDialogueCameraMode::SceneCamera || Mode == EDialogueCameraMode::Actor)", EditConditionHides))
	float BlendTime = 0.25f;
};

UCLASS(BlueprintType)
class NARRATIVESYSTEMRUNTIME_API UDialogueCameraProfile : public UDataAsset
{
	GENERATED_BODY()

public:
	UDialogueCameraProfile() { DefaultShot.Mode = EDialogueCameraMode::KeepCurrent; }

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Camera")
	FDialogueCameraShot DefaultShot;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Camera", meta=(ClampMin="0"))
	float BlendInTime = 0.25f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Camera", meta=(ClampMin="0"))
	float BlendOutTime = 0.25f;
};
