// Copyright Ironic Studio. All Rights Reserved.
#include "NarrativeSystemComponent.h"
#include "Narrative/Dialogue.h"
#include "Narrative/NarrativeCameraDirector.h"
#include "Engine/World.h"
#include "Components/UIControlComponent.h"

bool UNarrativeInteractionModeNodeInfo::Validate(const UDialogue* Definition, FString& Diagnostic) const
{
	Diagnostic.Reset();
	if (InteractionMode != EDialogueInteractionMode::FreeMovement) { return true; }
	for (int32 Index = 0; Index < KeepStoryModeParticipants.Num(); ++Index)
	{
		const auto& Participant = KeepStoryModeParticipants[Index];
		bool bValid = false;
		if (Participant.Source == EDialogueStoryModeParticipantSource::Speaker)
		{
			bValid = Participant.SpeakerGuid.IsValid() && Definition && Definition->Speakers.ContainsByPredicate([&Participant](const FSpeakerData& Speaker)
			{
				return Speaker.SpeakerGuid == Participant.SpeakerGuid;
			});
		}
		else if (Participant.Source == EDialogueStoryModeParticipantSource::ParticipantTag) { bValid = !Participant.ParticipantTag.IsNone(); }
		if (!bValid)
		{
			Diagnostic = FString::Printf(TEXT("Keep Story Mode Participants entry %d requires a valid Dialogue Speaker or a non-empty Participant Tag."), Index + 1);
			return false;
		}
	}
	return true;
}

EDialogueAdvanceMode UNarrativeSystemComponent::GetAdvanceMode() const
{
	return InteractionMode == EDialogueInteractionMode::FreeMovement ? EDialogueAdvanceMode::Auto : AdvanceMode;
}

void UNarrativeSystemComponent::SetAdvanceMode(EDialogueAdvanceMode Mode)
{
	if (!IsDialogueActive()) { return; }
	AdvanceMode = Mode;
	ArmAutoAdvance();
}

void UNarrativeSystemComponent::SetInteractionMode(EDialogueInteractionMode Mode)
{
	SetInteractionModeWithParticipants(Mode, {});
}

void UNarrativeSystemComponent::SetInteractionModeWithParticipants(
	EDialogueInteractionMode Mode, const TArray<FDialogueStoryModeParticipant>& Participants)
{
	FScopedDialogueOperation Operation(*this);
	if ((State == ENarrativePlaybackState::WaitingForQTE && Mode != EDialogueInteractionMode::Focused) ||
		!IsDialogueActive() || bChangingInteraction || bUpdatingDialogueWidget || State == ENarrativePlaybackState::WaitingForUI ||
		(State == ENarrativePlaybackState::PlayingCutscene && Mode == EDialogueInteractionMode::FreeMovement)) { return; }
	if (Mode == EDialogueInteractionMode::FreeMovement && bSequenceGraphYielded)
	{
		const uint64 Request = Generation;
		ReleaseCutscene();
		if (Request != Generation || !IsDialogueActive()) { return; }
	}
	InteractionMode = Mode;
	RetainedStoryModeParticipants = Mode == EDialogueInteractionMode::FreeMovement ? Participants : TArray<FDialogueStoryModeParticipant>();
	ApplyInteraction();
	ArmAutoAdvance();
}

void UNarrativeSystemComponent::ApplyInteraction(bool bForceNotify)
{
	if (!IsDialogueActive() || bChangingInteraction) { return; }
	TGuardValue<bool> Guard(bChangingInteraction, true);
	const uint64 Request = Generation;
	RefreshParticipantStoryRequests();
	if (Generation != Request) { return; }
	const auto Effective = GetInteractionMode();
	if (Effective == EDialogueInteractionMode::Focused)
	{
		if (!DialogueUIControl.IsValid())
		{
			UUIControlComponent* UI = GetOwner() ? GetOwner()->FindComponentByClass<UUIControlComponent>() : nullptr;
			// Publish the owner before requesting: mode listeners may synchronously cancel this dialogue.
			DialogueUIControl = UI;
			if (UI && !UI->RequestUIControl(this)) { DialogueUIControl.Reset(); }
		}
	}
	else { ReleaseUIControl(); }
	if (Generation != Request) { return; }
	if (Effective == EDialogueInteractionMode::FreeMovement)
	{
		if (CameraDirector) { CameraDirector->End(); CameraDirector = nullptr; }
	}
	else if (bEnableDialogueCamera && !CameraDirector)
	{
		UClass* Class = CameraDirectorClass ? CameraDirectorClass.Get() : UNarrativeCameraDirector::StaticClass();
		if (Class->HasAnyClassFlags(CLASS_Abstract)) { Class = UNarrativeCameraDirector::StaticClass(); }
		CameraDirector = NewObject<UNarrativeCameraDirector>(this, Class);
		const UDialogueCameraProfile* Profile = ActiveDialogue->CameraProfileOverride ? ActiveDialogue->CameraProfileOverride.Get() : DefaultCameraProfile.Get();
		CameraDirector->Initialize(this, SessionContext, Profile);
	}
	if (Generation != Request) { return; }
	RefreshDialogueWidget();
	if (Generation != Request) { return; }
	if (bForceNotify || Effective != NotifiedMode)
	{
		NotifiedMode = Effective;
		OnInteractionModeChanged.Broadcast(Effective);
	}
}

void UNarrativeSystemComponent::ReleaseUIControl()
{
	UUIControlComponent* UI = DialogueUIControl.Get();
	DialogueUIControl.Reset();
	if (UI) { UI->ReleaseUIControl(this); }
}

void UNarrativeSystemComponent::ClearLinePresentation()
{
	if (GetWorld()) { GetWorld()->GetTimerManager().ClearTimer(AutoTimer); }
	++PresentationToken;
	bWaitText = bWaitVoice = false;
	ReadyAt = -1;
	const bool bWasPresented = bHasPresentedLine;
	bHasPresentedLine = false;
	bSequenceSubtitlePresented = false;
	SequenceSpeakerGuid.Invalidate();
	SequenceSubtitleTag = FGameplayTag();
	SequenceSubtitleId = NAME_None;
	ActiveSubtitleSection.Invalidate();
	if (bWasPresented)
	{
		TGuardValue<bool> Guard(bPumping, true);
		const uint64 Expected = Generation;
		ClearDialogueWidgetLine();
		if (Expected == Generation) { OnLinePresentationCleared.Broadcast(); }
	}
}

void UNarrativeSystemComponent::StartLinePresentation()
{
	ClearLinePresentation();
	LineStarted = GetWorld() ? GetWorld()->GetTimeSeconds() : 0;
	auto Safe = [](float Value, float Default) { return FMath::IsFinite(Value) ? Value : Default; };
	const float Rate = FMath::Max(1.f, Safe(ActiveDialogue->CharactersPerSecond, 15));
	const float Minimum = FMath::Max(0.1f, Safe(ActiveDialogue->MinimumLineDuration, 1));
	ReadingDuration = FMath::Clamp(CurrentLine.AutoAdvanceDuration >= 0 ?
		Safe(CurrentLine.AutoAdvanceDuration, Minimum) : FMath::Max(Minimum, CurrentLine.DialogueText.ToString().Len() / Rate), 0.1f, 120.f);
	LineDelay = FMath::Clamp(Safe(ActiveDialogue->AutoAdvanceDelay, 0.5f), 0.f, 30.f);
}

bool UNarrativeSystemComponent::BeginLinePresentation(int64 Token, bool bText, bool bVoice)
{
	if (Token != PresentationToken || State != ENarrativePlaybackState::WaitingForAdvance) { return false; }
	bWaitText = bText;
	bWaitVoice = bVoice;
	ReadyAt = -1;
	return true;
}

void UNarrativeSystemComponent::ReportLineTextCompleted(int64 Token)
{
	if (Token == PresentationToken && State == ENarrativePlaybackState::WaitingForAdvance) { bWaitText = false; }
}

void UNarrativeSystemComponent::ReportLineVoiceCompleted(int64 Token)
{
	if (Token == PresentationToken && State == ENarrativePlaybackState::WaitingForAdvance) { bWaitVoice = false; }
}

void UNarrativeSystemComponent::ArmAutoAdvance()
{
	UWorld* World = GetWorld();
	if (!World) { return; }
	World->GetTimerManager().ClearTimer(AutoTimer);
	if (State == ENarrativePlaybackState::WaitingForAdvance && GetAdvanceMode() == EDialogueAdvanceMode::Auto)
	{
		World->GetTimerManager().SetTimer(AutoTimer, this, &UNarrativeSystemComponent::TickAutoAdvance, 0.05f, true);
	}
}

void UNarrativeSystemComponent::TickAutoAdvance()
{
	if (State != ENarrativePlaybackState::WaitingForAdvance || GetAdvanceMode() != EDialogueAdvanceMode::Auto) { return; }
	const double Now = GetWorld()->GetTimeSeconds();
	// Bound missing/failed presenter callbacks. Game time naturally stops while paused.
	if (Now - LineStarted >= FMath::Max(60.f, ReadingDuration)) { bWaitText = bWaitVoice = false; }
	if (bWaitText || bWaitVoice || Now - LineStarted < ReadingDuration) { return; }
	if (ReadyAt < 0) { ReadyAt = Now + LineDelay; }
	if (Now >= ReadyAt) { AdvanceDialogue(); }
}
