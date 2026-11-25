// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "Narrative/DialogueSequenceSubtitle.h"
#include "NarrativeSequenceLibrary.generated.h"

class ULevelSequencePlayer;

// Legacy Event Track endpoints and native subtitle Sections share the same receiving Narrative playback.
UCLASS()
class NARRATIVESYSTEMRUNTIME_API UNarrativeSequenceLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	// SequenceContext defaults to the Director's Self. Only the owning active Narrative playback can receive this request.
	UFUNCTION(BlueprintCallable, Category="Narrative|Sequence",
		meta=(DefaultToSelf="SequenceContext", DisplayName="Show Dialogue Subtitle"))
	static bool ShowDialogueSubtitle(UObject* SequenceContext, const FDialogueSequenceSubtitle& Subtitle);

	// An empty ID clears the current subtitle; a non-empty ID clears only the matching request.
	UFUNCTION(BlueprintCallable, Category="Narrative|Sequence",
		meta=(DefaultToSelf="SequenceContext", DisplayName="Clear Dialogue Subtitle"))
	static bool ClearDialogueSubtitle(UObject* SequenceContext, FName SubtitleId = NAME_None);

public:
	// Native Section evaluation uses an instance handle, independent of an authored subtitle name.
	static bool RegisterSubtitleSection(ULevelSequencePlayer* Player, FGuid Handle, FGuid SectionKey, uint32 SequenceId,
		int32 Priority, const FDialogueSequenceSubtitle& Subtitle);
	static void UnregisterSubtitleSection(ULevelSequencePlayer* Player, FGuid Handle);
};
