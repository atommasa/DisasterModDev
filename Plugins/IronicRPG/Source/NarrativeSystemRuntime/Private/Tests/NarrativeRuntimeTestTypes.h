// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "Blueprint/UserWidget.h"
#include "Widgets/WidgetBase.h"
#include "Narrative/Dialogue.h"
#include "NarrativeRuntimeGraph.h"
#include "NarrativeSystemComponent.h"
#include "Nodes/NarrativeBranchNodeInfo.h"
#include "Nodes/NarrativePlayerOptionsNodeInfo.h"
#include "Narrative/NarrativeCameraDirector.h"
#include "Widgets/DialogueTransitionWidget.h"
#include "Narrative/NarrativeNodeEvents.h"
#include "NarrativeRuntimeTestTypes.generated.h"

UCLASS(Hidden)
class ANarrativeMoveTestController : public AAIController
{
	GENERATED_BODY()

public:
	virtual FPathFollowingRequestResult MoveTo(const FAIMoveRequest& MoveRequest, FNavPathSharedPtr* OutPath = nullptr) override;
};

UCLASS()
class UNarrativeFadeTestWidget : public UDialogueTransitionWidget
{
	GENERATED_BODY()

public:
	void TickTestAnimation(float DeltaTime);
	void StopTestAnimation();

protected:
	virtual void NativeOnInitialized() override;
};

UCLASS()
class UNarrativeFadeMissingAnimationsWidget : public UDialogueTransitionWidget
{
	GENERATED_BODY()
};

UCLASS()
class UNarrativeFadeCancellingWidget : public UNarrativeFadeTestWidget
{
	GENERATED_BODY()

protected:
	virtual void NativeOnInitialized() override;
};

UCLASS()
class UNarrativeRuntimeDefaultWidget : public UWidgetBase
{
	GENERATED_BODY()
};

UCLASS()
class UNarrativeRuntimeSpecialWidget : public UWidgetBase
{
	GENERATED_BODY()
};

UCLASS()
class UNarrativeRuntimeFreeWidget : public UUserWidget
{
	GENERATED_BODY()
};

UCLASS()
class UNarrativeRuntimeTestDialogue : public UDialogue
{
	GENERATED_BODY()

public:
	UNarrativeRuntimeTestDialogue() { bAllowReplay = true; }

	virtual const UNarrativeRuntimeGraph* GetRuntimeGraph() const override
	{
		// Native constructors do not copy arbitrary test-time CDO edits like Blueprint defaults do.
		return GetDefault<UNarrativeRuntimeTestDialogue>()->TestGraph;
	}
	virtual FText GetDialogueVariable_Implementation(const UNarrativeNodeInfo*, const FDialogueLine&, const FName&) override
	{
		return FText::AsNumber(Score);
	}

	UFUNCTION()
	bool TestBranch() const { return Score == 42; }

	UFUNCTION()
	bool TestOption(const UNarrativePlayerOptionsNodeInfo* NodeInfo, int32 OptionIndex) const { return OptionIndex > 0 || bAllowFirst; }

	UFUNCTION()
	void TestLineEvent(EDialogueEventType DialogueEventType)
	{
		Events.Add(DialogueEventType);
		if (GetDefault<UNarrativeRuntimeTestDialogue>()->bCancelOnStart && DialogueEventType == EDialogueEventType::Starts)
		{
			GetNarrativeComponent()->StopDialogue();
		}
	}

 UFUNCTION()
 void TestQTEEvent(bool bSuccess, ENarrativeQTEResult Result)
 { NodeEvents.Add(FString::Printf(TEXT("QTE:%d:%d"), bSuccess, int32(Result))); NotifyTest(TEXT("QTE")); }
 UFUNCTION()
 void TestPresentationEvent(ENarrativeUIResult Result)
 { NodeEvents.Add(FString::Printf(TEXT("UI:%d"), int32(Result))); NotifyTest(TEXT("UI")); }
 UFUNCTION()
 void TestVariablesEvent() { NodeEvents.Add(FString::Printf(TEXT("Variables:%d"), Score)); NotifyTest(TEXT("Variables")); }
 UFUNCTION()
 void TestCameraEvent() { NodeEvents.Add(TEXT("Camera")); NotifyTest(TEXT("Camera")); }
 UFUNCTION()
 void TestModeEvent(EDialogueInteractionMode PreviousMode, EDialogueInteractionMode NewMode)
 { NodeEvents.Add(FString::Printf(TEXT("Mode:%d:%d"), int32(PreviousMode), int32(NewMode))); NotifyTest(TEXT("Mode")); }
 UFUNCTION()
 void TestFadeEvent(EScreenTransitionResult Result)
 { NodeEvents.Add(FString::Printf(TEXT("Fade:%d"), int32(Result))); NotifyTest(TEXT("Fade")); }
 UFUNCTION()
 void TestSequenceEvent(ENarrativeSequenceEventType EventType, FName MarkID)
 { NodeEvents.Add(FString::Printf(TEXT("Sequence:%d:%s"), int32(EventType), *MarkID.ToString())); NotifyTest(TEXT("Sequence")); }
 UFUNCTION()
 void TestInvalidNodeEvent(int32 WrongParameter) {}
 void NotifyTest(FName Kind)
 { if (const auto& Hook = GetDefault<UNarrativeRuntimeTestDialogue>()->OnNotification) { Hook(this, Kind); } }

public:
 TArray<FString> NodeEvents;
 TFunction<void(UNarrativeRuntimeTestDialogue*, FName)> OnNotification;

public:
	UPROPERTY()
	TObjectPtr<UNarrativeRuntimeGraph> TestGraph;

	UPROPERTY()
	int32 Score = 7;

	UPROPERTY()
	bool bAllowFirst = true;

	UPROPERTY()
	bool bCancelOnStart = false;

	TArray<EDialogueEventType> Events;
};

UCLASS()
class UNarrativeRuntimeCancellingCameraDirector : public UNarrativeCameraDirector
{
	GENERATED_BODY()

public:
	virtual bool CalculateActorShot_Implementation(AActor*, const FDialogueCameraShot&, FTransform&, float&) const override
	{
		if (auto* Playback = GetTypedOuter<UNarrativeSystemComponent>()) { Playback->StopDialogue(); }
		return false;
	}
};

UCLASS()
class UNarrativeRuntimeOnceDialogue : public UNarrativeRuntimeTestDialogue
{
	GENERATED_BODY()

public:
	UNarrativeRuntimeOnceDialogue()
	{
		bAllowReplay = false;
		DialogueId = FGuid(0xF10C82A3, 0xF61346DA, 0x9C017210, 0x9234A167);
	}
};

UCLASS()
class UNarrativeRuntimeReplayableDialogue : public UNarrativeRuntimeOnceDialogue
{
	GENERATED_BODY()

public:
	UNarrativeRuntimeReplayableDialogue() { bAllowReplay = true; }
};

UCLASS()
class UNarrativeRuntimeTrueCondition : public UNarractiveCondition
{
	GENERATED_BODY()

public:
	virtual bool ExecuteCondition_Implementation() const override
	{
		return GetDialogue() != nullptr && GetDialogue()->GetNarrativeComponent() != nullptr;
	}
};

UCLASS()
class UNarrativeRuntimeObserver : public UObject
{
	GENERATED_BODY()

public:
	UFUNCTION()
	void LineCleared() { ++ClearedCount; if (OnCleared) { OnCleared(); } }

	UFUNCTION()
	void MontageStarted(UAnimMontage* Montage) { if (OnMontageStarted) { OnMontageStarted(); } }

	UFUNCTION()
	void NodeEvent(UNarrativeNodeInfo* NodeInfo) { ++NodeEventCount; if (OnNodeEvent) { OnNodeEvent(); } }

	UFUNCTION()
	void StoryModeChanged(bool bRequested) { if (OnStoryModeChanged) { OnStoryModeChanged(bRequested); } }

	UFUNCTION()
	void Ended(ENarrativeEndReason Reason, const FString& Diagnostic)
	{
		++EndCount;
		LastReason = Reason;
		if (OnEnded) { OnEnded(); }
	}

	UFUNCTION()
	void Line(const FText& Speaker, const FDialogueLine& Value, FGameplayTag PresentationTag)
	{
		++LineCount;
		LastSpeakerName = Speaker;
		LastPresentedLine = Value;
		ObservedSpeaker = Component->GetCurrentSpeakerActor();
		ObservedSource = Component->GetDialogueSource();
		ObservedSpeakerGuid = Component->GetCurrentSpeakerGuid();
		LastLineTag = PresentationTag;
		if (bAdvanceInCallback)
		{
			Component->AdvanceDialogue();
		}
		if (OnLine) { OnLine(); }
	}

	UFUNCTION()
	void Options(const TArray<FNarrativeOptionView>& Value, FGameplayTag PresentationTag)
	{
		++OptionsCount;
		LastOptionsTag = PresentationTag;
	}

public:
	UPROPERTY()
	TObjectPtr<UNarrativeSystemComponent> Component;

public:
	UFUNCTION()
	void PlaybackStarted(const FDialoguePlaybackInfo& Playback)
	{
		PlaybackStarts.Add(Playback);
		if (OnPlaybackStarted) { OnPlaybackStarted(Playback); }
	}

	UFUNCTION()
	void PlaybackEnded(const FDialoguePlaybackInfo& Playback, ENarrativeEndReason Reason, const FString& Diagnostic)
	{
		PlaybackEnds.Add(Playback); PlaybackReasons.Add(Reason); PlaybackDiagnostics.Add(Diagnostic);
		if (OnPlaybackEnded) { OnPlaybackEnded(Playback, Reason); }
	}

public:
	UFUNCTION()
	void ControlModeChanged(const int32& Mode) { if (OnControlMode) { OnControlMode(Mode); } }

public:
	UPROPERTY()
	TArray<FDialoguePlaybackInfo> PlaybackStarts;
	UPROPERTY()
	TArray<FDialoguePlaybackInfo> PlaybackEnds;
	TArray<ENarrativeEndReason> PlaybackReasons;
	TArray<FString> PlaybackDiagnostics;
	TFunction<void(const FDialoguePlaybackInfo&)> OnPlaybackStarted;
	TFunction<void(const FDialoguePlaybackInfo&, ENarrativeEndReason)> OnPlaybackEnded;
	TFunction<void(int32)> OnControlMode;
	TFunction<void()> OnNodeEvent;
	TFunction<void(bool)> OnStoryModeChanged;
	int32 EndCount = 0;
	int32 ClearedCount = 0;
	TFunction<void()> OnCleared;
	TFunction<void()> OnMontageStarted;
	int32 NodeEventCount = 0;
	int32 LineCount = 0;
	int32 OptionsCount = 0;
	FGameplayTag LastLineTag;
	FGameplayTag LastOptionsTag;
	bool bAdvanceInCallback = false;
	TFunction<void()> OnEnded;
	TFunction<void()> OnLine;
	FText LastSpeakerName;
	FDialogueLine LastPresentedLine;
	TWeakObjectPtr<AActor> ObservedSpeaker;
	TWeakObjectPtr<AActor> ObservedSource;
	FGuid ObservedSpeakerGuid;
	ENarrativeEndReason LastReason = ENarrativeEndReason::Completed;
};
