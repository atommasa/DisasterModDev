// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Narrative/DialogueCameraTypes.h"
#include "MovieSceneObjectBindingID.h"
#include "Narrative/Sequence/NarrativeSequenceMarks.h"
#include "Nodes/NarrativeNodeInfo.h"
#include "NarrativeCutsceneNodeInfo.generated.h"

class UDialogue;
class AEnemyGroup;

UENUM()
enum class EDialogueSequenceExitCamera : uint8
{
	SequenceDefault UMETA(DisplayName="Sequencer Default"),
	Gameplay UMETA(DisplayName="Gameplay Camera"),
	PreviousView UMETA(DisplayName="Pre-Sequence Camera"),
	DialogueShot UMETA(DisplayName="Dialogue Camera Shot")
};

struct FDialogueSequenceSpeakerBinding
{
	FGuid SpeakerGuid;
	FMovieSceneObjectBindingID ObjectBinding;
	FName Id;
	bool bReplaceable = false;
};

USTRUCT(BlueprintType)
struct NARRATIVESYSTEMRUNTIME_API FDialogueSequenceEnemyGroupBinding
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Enemy Groups")
	TSoftObjectPtr<AEnemyGroup> EnemyGroupReference;
	// One native root-level Spawnable per reservation. This is a binding identity, not an Actor or Tag.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Enemy Groups", meta=(DisplayName="Spawnable"))
	FGuid BindingId;
	// All reservations in this node are created before any selected group is sealed.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Enemy Groups")
	bool bCompleteRegistration = true;
};

// Plays from a native LS mark or Playback Start, following mark jumps and optional Graph handoff rules.
UCLASS()
class NARRATIVESYSTEMRUNTIME_API UNarrativeCutsceneNodeInfo : public UNarrativeNodeInfo
{
	GENERATED_BODY()

public:
	UNarrativeCutsceneNodeInfo()
	{
		ExitCameraShot.Mode = EDialogueCameraMode::Actor;
		ExitCameraShot.Target = EDialogueCameraTarget::Player;
	}

	bool ResolveMarkPlan(FDialogueSequenceMarkPlan& Plan, FString& Diagnostic) const;
	bool ValidateEnemyGroupBindings(FString& Diagnostic) const;

	TArray<FName> GetSpeakerSlotNames() const;
	FGuid GetSpeakerAssignment(FName Id) const;
	bool ResolveSpeakerBindings(const UDialogue* Definition, TArray<FDialogueSequenceSpeakerBinding>& Bindings, FString& Diagnostic) const;

	UFUNCTION()
	TArray<FString> GetMarkIDOptions() const;

public:
	UPROPERTY(EditAnywhere, Category="Enemy Groups")
	TArray<FDialogueSequenceEnemyGroupBinding> EnemyGroupBindings;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Cutscene")
	class ULevelSequence* Cutscene = nullptr;

	// Native LS Marked Frame label. None starts at Playback Start; marks encountered later still execute their rules.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Cutscene", meta=(GetOptions="GetMarkIDOptions"))
	FName StartMarkID;

	// Applied on natural completion after Sequencer releases its camera.
	UPROPERTY(EditAnywhere, Category="Camera Handoff")
	EDialogueSequenceExitCamera ExitCameraTarget = EDialogueSequenceExitCamera::SequenceDefault;

	UPROPERTY(EditAnywhere, Category="Camera Handoff", meta=(EditCondition="ExitCameraTarget == EDialogueSequenceExitCamera::DialogueShot", EditConditionHides))
	FDialogueCameraShot ExitCameraShot;

	// Keys are Level Sequence speaker IDs. Older assets may still use the previous full binding tag as the key.
	UPROPERTY(EditAnywhere, Category="Sequence Speakers")
	TMap<FName, FGuid> SpeakerAssignments;

};
