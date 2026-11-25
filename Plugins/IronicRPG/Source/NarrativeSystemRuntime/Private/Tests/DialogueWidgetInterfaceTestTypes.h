// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "Blueprint/UserWidget.h"
#include "Narrative/DialogueWidgetInterface.h"
#include "DialogueWidgetInterfaceTestTypes.generated.h"

UCLASS(Hidden)
class UDialogueWidgetInterfaceTestWidget : public UUserWidget, public IDialogueWidgetInterface
{
	GENERATED_BODY()
public:
	virtual void InitializeDialogueWidget_Implementation(UNarrativeSystemComponent* InComponent) override { Component = InComponent; }
	virtual void PresentDialogueLine_Implementation(const FText& SpeakerName, const FDialogueLine& Line, FGameplayTag Tag) override
	{ Speaker = SpeakerName; CurrentLine = Line; PresentationTag = Tag; Options.Reset(); }
	virtual void PresentDialogueOptions_Implementation(const TArray<FNarrativeOptionView>& InOptions, FGameplayTag Tag) override
	{ Options = InOptions; PresentationTag = Tag; }
	virtual void ClearDialogueLine_Implementation() override { Speaker = FText(); CurrentLine = FDialogueLine(); }
	virtual void EndDialoguePresentation_Implementation(ENarrativeEndReason Reason, const FString& Diagnostic) override
	{ LastReason = Reason; LastDiagnostic = Diagnostic; ClearDialogueLine_Implementation(); Options.Reset(); Component = nullptr; }
public:
	UPROPERTY()
	TObjectPtr<UNarrativeSystemComponent> Component;
	FText Speaker;
	FDialogueLine CurrentLine;
	FGameplayTag PresentationTag;
	TArray<FNarrativeOptionView> Options;
	ENarrativeEndReason LastReason = ENarrativeEndReason::Completed;
	FString LastDiagnostic;
};

// Optional presentation hooks have safe defaults for native implementations.
UCLASS(Hidden)
class UDialogueWidgetInterfaceMinimalTestWidget : public UUserWidget, public IDialogueWidgetInterface
{
	GENERATED_BODY()
};
