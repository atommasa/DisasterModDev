// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "DialogueAnimationTypes.generated.h"

class UAnimMontage;

UENUM(BlueprintType)
enum class EDialogueAnimationTarget : uint8 { CurrentSpeaker, Player, Speaker };

// Optional node action, independent of dialogue text and voice.
USTRUCT(BlueprintType)
struct NARRATIVESYSTEMRUNTIME_API FDialogueAnimationSettings
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Animation")
	TSoftObjectPtr<UAnimMontage> Montage;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Target")
	EDialogueAnimationTarget Target = EDialogueAnimationTarget::CurrentSpeaker;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Target",
		meta=(EditCondition="Target == EDialogueAnimationTarget::Speaker", EditConditionHides))
	FGuid SpeakerGuid;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Playback", meta=(ClampMin="0.01"))
	float PlayRate = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Playback", meta=(ClampMin="0"))
	float StartTime = 0;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Playback")
	FName StartSection;

	// A line and its animation run together. Waiting joins both before leaving the node.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Playback")
	bool bWaitForCompletion = false;

	// Session cleanup stops only the exact instance started by this request.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Playback", meta=(ClampMin="0"))
	float CancelBlendOut = 0.2f;
};
