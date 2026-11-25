// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Narrative/DialogueDataTypes.h"
#include "NarrativePlaybackTypes.generated.h"

UENUM(BlueprintType)
enum class ENarrativePlaybackState : uint8
{
	Idle,
	Executing,
	WaitingForAdvance,
	WaitingForOption,
	PlayingCutscene,
	PlayingTransition,
	PlayingAnimation,
	WaitingForQTE,
	WaitingForUI,
	MovingSpeaker,
	WaitingForQuestAcceptance
};

UENUM(BlueprintType)
enum class ENarrativeEndReason : uint8
{
	Completed,
	Cancelled,
	Failed
};

class UDialogue;
class UNarrativeSystemComponent;

// Immutable identity shared by the start and end notifications of one accepted playback.
USTRUCT(BlueprintType)
struct NARRATIVESYSTEMRUNTIME_API FDialoguePlaybackInfo
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintReadOnly, Category="Narrative|Dialogue")
	FGuid PlaybackId;

	UPROPERTY(BlueprintReadOnly, Category="Narrative|Dialogue")
	FGuid DialogueId;

	// Invalid for Default Start.
	UPROPERTY(BlueprintReadOnly, Category="Narrative|Dialogue")
	FGuid StartId;

	UPROPERTY(BlueprintReadOnly, Category="Narrative|Dialogue")
	TSubclassOf<UDialogue> DialogueClass;

	UPROPERTY(BlueprintReadOnly, Category="Narrative|Dialogue")
	TObjectPtr<UNarrativeSystemComponent> Component;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FDialoguePlaybackStarted, const FDialoguePlaybackInfo&, Playback);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FDialoguePlaybackEnded, const FDialoguePlaybackInfo&, Playback,
	ENarrativeEndReason, Reason, const FString&, Diagnostic);

USTRUCT(BlueprintType)
struct NARRATIVESYSTEMRUNTIME_API FNarrativeOptionView
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadOnly, Category="Narrative")
	FGuid OptionGuid;

	UPROPERTY(BlueprintReadOnly, Category="Narrative")
	FDialogueLine Line;

	UPROPERTY(BlueprintReadOnly, Category="Narrative")
	bool bSelectable = false;

	UPROPERTY(BlueprintReadOnly, Category="Narrative")
	bool bPreviouslySelected = false;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FNarrativeLineCleared);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FNarrativeLinePresented, const FText&, SpeakerName, const FDialogueLine&, Line, FGameplayTag, PresentationTag);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FNarrativeOptionsPresented, const TArray<FNarrativeOptionView>&, Options, FGameplayTag, PresentationTag);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FNarrativePlaybackEnded, ENarrativeEndReason, Reason, const FString&, Diagnostic);
