// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "Narrative/NarrativePlaybackTypes.h"
#include "DialogueWidgetInterface.generated.h"

class UNarrativeSystemComponent;

// Presentation contract shared by focused pages, passive subtitles and specialized dialogue widgets.
UINTERFACE(BlueprintType, Blueprintable)
class NARRATIVESYSTEMRUNTIME_API UDialogueWidgetInterface : public UInterface
{
	GENERATED_BODY()
};

// NarrativeComponent owns creation/removal and dispatch; implementations own visuals and presentation work.
class NARRATIVESYSTEMRUNTIME_API IDialogueWidgetInterface
{
	GENERATED_BODY()
public:
	// Called once for a new widget before presenting content. Cache the component for input and presentation tokens.
	UFUNCTION(BlueprintCallable, BlueprintNativeEvent, Category="Narrative|Dialogue|UI")
	void InitializeDialogueWidget(UNarrativeSystemComponent* NarrativeComponent);
	virtual void InitializeDialogueWidget_Implementation(UNarrativeSystemComponent* NarrativeComponent) {}

	// Display the resolved name and line. Replace the previous line and dismiss any previous option list.
	UFUNCTION(BlueprintCallable, BlueprintNativeEvent, Category="Narrative|Dialogue|UI")
	void PresentDialogueLine(const FText& SpeakerName, const FDialogueLine& Line, FGameplayTag PresentationTag);
	virtual void PresentDialogueLine_Implementation(const FText& SpeakerName, const FDialogueLine& Line, FGameplayTag PresentationTag) {}

	// Replace the complete option list. An empty array clears it; preserve OptionGuid and selectable/selected flags.
	UFUNCTION(BlueprintCallable, BlueprintNativeEvent, Category="Narrative|Dialogue|UI")
	void PresentDialogueOptions(const TArray<FNarrativeOptionView>& Options, FGameplayTag PresentationTag);
	virtual void PresentDialogueOptions_Implementation(const TArray<FNarrativeOptionView>& Options, FGameplayTag PresentationTag) {}

	// Stop this line's text/audio work and clear its speaker/text. Keep the widget and any option list alive.
	UFUNCTION(BlueprintCallable, BlueprintNativeEvent, Category="Narrative|Dialogue|UI")
	void ClearDialogueLine();
	virtual void ClearDialogueLine_Implementation() {}

	// Stop all presentation work and clear content. This does not advance/stop dialogue or remove the widget.
	UFUNCTION(BlueprintCallable, BlueprintNativeEvent, Category="Narrative|Dialogue|UI")
	void EndDialoguePresentation(ENarrativeEndReason Reason, const FString& Diagnostic);
	virtual void EndDialoguePresentation_Implementation(ENarrativeEndReason Reason, const FString& Diagnostic) {}
};
