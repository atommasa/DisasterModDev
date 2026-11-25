// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "Nodes/NarrativeNodeInfo.h"
#include "Narrative/DialogueDataTypes.h"
#include "NarrativeInteractionModeNodeInfo.generated.h"

class UDialogue;

UENUM(BlueprintType)
enum class EDialogueStoryModeParticipantSource : uint8
{
	Speaker,
	ParticipantTag
};

USTRUCT(BlueprintType)
struct NARRATIVESYSTEMRUNTIME_API FDialogueStoryModeParticipant
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Interaction")
	EDialogueStoryModeParticipantSource Source = EDialogueStoryModeParticipantSource::Speaker;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Interaction", meta=(EditCondition="Source == EDialogueStoryModeParticipantSource::Speaker", EditConditionHides, DisplayName="Speaker"))
	FGuid SpeakerGuid;

	// Matches Actor Tags only on this playback's registered participants, including native LS spawnables.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Interaction", meta=(EditCondition="Source == EDialogueStoryModeParticipantSource::ParticipantTag", EditConditionHides))
	FName ParticipantTag;
};

UCLASS()
class NARRATIVESYSTEMRUNTIME_API UNarrativeInteractionModeNodeInfo : public UNarrativeNodeInfo
{
	GENERATED_BODY()
public:
	bool Validate(const UDialogue* Definition, FString& Diagnostic) const;

public:
	UPROPERTY(EditAnywhere, Category="Interaction")
	EDialogueInteractionMode InteractionMode = EDialogueInteractionMode::Focused;

	// Replaces the previous node's keep list. Empty means release all automatic requests in FreeMovement.
	UPROPERTY(EditAnywhere, Category="Interaction", meta=(EditCondition="InteractionMode == EDialogueInteractionMode::FreeMovement", EditConditionHides))
	TArray<FDialogueStoryModeParticipant> KeepStoryModeParticipants;
};
