// Copyright Ironic Studio. All Rights Reserved.

#include "NarrativeSystemComponent.h"
#include "Narrative/Dialogue.h"
#include "NarrativeRuntimeGraph.h"
#include "LevelSequencePlayer.h"
#include "Engine/World.h"
#include "UObject/StrongObjectPtr.h"

bool UNarrativeSystemComponent::IsSequenceSubtitleSource(const ULevelSequencePlayer* Source) const
{
	return IsValid(Source) && Source == SequencePlayer && !bSequenceGraphYielded && State == ENarrativePlaybackState::PlayingCutscene &&
		!bFinishing && !bEndingPlay && GetWorld() && GetWorld()->IsGameWorld() && Source->GetWorld() == GetWorld() &&
		(Source->IsPlaying() || Source->IsPaused());
}

bool UNarrativeSystemComponent::PresentSequenceSubtitle(ULevelSequencePlayer* Source, const FDialogueSequenceSubtitle& Subtitle)
{
	FScopedDialogueOperation Operation(*this);
	if (!IsSequenceSubtitleSource(Source) || bChangingSequenceSubtitle || (!SubtitleSections.IsEmpty() && !bApplyingSubtitleSection)) { return false; }
	TStrongObjectPtr<UNarrativeSystemComponent> Self(this);
	TStrongObjectPtr<UDialogue> Session(ActiveDialogue);
	TStrongObjectPtr<UNarrativeRuntimeGraph> Graph(ActiveGraph);
	TGuardValue<bool> Changing(bChangingSequenceSubtitle, true);
	TGuardValue<bool> Pumping(bPumping, true);
	const uint64 Request = Generation;
	if (Subtitle.Text.IsEmpty()) { LastDiagnostic = TEXT("Sequence subtitle text is empty. Use Clear Dialogue Subtitle to hide it."); return false; }
	const FSpeakerData* Participant = nullptr;
	if (Subtitle.SpeakerGuid.IsValid() || Subtitle.SpeakerId.IsValid())
	{
		for (const FSpeakerData& Speaker : Session->Speakers)
		{
			const bool bMatches = Subtitle.SpeakerGuid.IsValid() ? Speaker.SpeakerGuid == Subtitle.SpeakerGuid :
				Speaker.SpeakerSource == ESpeakerSource::CharacterId && Speaker.SpeakerId == Subtitle.SpeakerId;
			if (!bMatches) { continue; }
			if (Participant) { LastDiagnostic = TEXT("Sequence subtitle speaker is ambiguous. Use the participant's Speaker Guid."); return false; }
			Participant = &Speaker;
		}
		if (!Participant) { LastDiagnostic = TEXT("Sequence subtitle speaker is not a participant of the active Dialogue."); return false; }
	}
	const FGuid SpeakerGuid = Participant ? Participant->SpeakerGuid : FGuid();
	const FText Name = !Subtitle.SpeakerName.IsEmpty() || !Participant ? Subtitle.SpeakerName : Participant->GetSpeakerDisplayName();
	if (!IsSequenceSubtitleSource(Source) || Generation != Request) { return false; }
	FDialogueLine Line;
	Line.DialogueText = Subtitle.Text;
	Line = ResolveLine(Line);
	if (!IsSequenceSubtitleSource(Source) || Generation != Request) { return false; }
	ClearLinePresentation();
	if (!IsSequenceSubtitleSource(Source) || Generation != Request) { return false; }
	CurrentLine = Line;
	SequenceSpeakerGuid = SpeakerGuid;
	SequenceSubtitleTag = Subtitle.PresentationTag;
	SequenceSubtitleId = Subtitle.SubtitleId;
	bSequenceSubtitlePresented = bHasPresentedLine = true;
	PublishLinePresentation(Name, Line, Subtitle.PresentationTag);
	return IsSequenceSubtitleSource(Source) && Generation == Request;
}

bool UNarrativeSystemComponent::ClearSequenceSubtitle(ULevelSequencePlayer* Source, FName SubtitleId)
{
	FScopedDialogueOperation Operation(*this);
	if (!IsSequenceSubtitleSource(Source) || bChangingSequenceSubtitle || !bSequenceSubtitlePresented ||
		(ActiveSubtitleSection.IsValid() && !bApplyingSubtitleSection) ||
		(!SubtitleId.IsNone() && SubtitleId != SequenceSubtitleId)) { return false; }
	TStrongObjectPtr<UNarrativeSystemComponent> Self(this);
	TStrongObjectPtr<UDialogue> Session(ActiveDialogue);
	TStrongObjectPtr<UNarrativeRuntimeGraph> Graph(ActiveGraph);
	TGuardValue<bool> Changing(bChangingSequenceSubtitle, true);
	TGuardValue<bool> Pumping(bPumping, true);
	CurrentLine = FDialogueLine();
	ClearLinePresentation();
	return true;
}

bool UNarrativeSystemComponent::RegisterSubtitleSection(ULevelSequencePlayer* Source, FGuid Handle, FGuid SectionKey,
	uint32 SequenceId, int32 Priority, const FDialogueSequenceSubtitle& Subtitle)
{
	if (!IsSequenceSubtitleSource(Source) || !Handle.IsValid()) { return false; }
	if (SubtitleSections.ContainsByPredicate([Handle](const auto& Entry) { return Entry.Handle == Handle; })) { return true; }
	FSubtitleSectionClaim& Claim = SubtitleSections.AddDefaulted_GetRef();
	Claim.Handle = Handle;
	Claim.SectionKey = SectionKey;
	Claim.SequenceId = SequenceId;
	Claim.Priority = Priority;
	Claim.Subtitle = Subtitle;
	return true;
}

void UNarrativeSystemComponent::UnregisterSubtitleSection(ULevelSequencePlayer* Source, FGuid Handle)
{
	if (Source != SequencePlayer) { return; }
	SubtitleSections.RemoveAll([Handle](const auto& Entry) { return Entry.Handle == Handle; });
	// Presentation is resolved once after evaluation, after all entering and leaving sections have updated their claims.
}

void UNarrativeSystemComponent::RefreshSubtitleSections(const UMovieSceneSequencePlayer& Source, FFrameTime, FFrameTime)
{
	FScopedDialogueOperation Operation(*this);
	if (&Source != SequencePlayer || !IsSequenceSubtitleSource(SequencePlayer) || bRefreshingSubtitleSections || bChangingSequenceSubtitle) { return; }
	TStrongObjectPtr<UNarrativeSystemComponent> Self(this);
	TStrongObjectPtr<UDialogue> Session(ActiveDialogue);
	TStrongObjectPtr<UNarrativeRuntimeGraph> Graph(ActiveGraph);
	TGuardValue<bool> Refreshing(bRefreshingSubtitleSections, true);
	TGuardValue<bool> Applying(bApplyingSubtitleSection, true);
	TGuardValue<bool> Pumping(bPumping, true);
	const uint64 Request = Generation;
	for (int32 Attempt = SubtitleSections.Num(); Attempt >= 0; --Attempt)
	{
		const FSubtitleSectionClaim* Winner = nullptr;
		for (const auto& Claim : SubtitleSections)
		{
			if (Claim.bRejected) { continue; }
			if (!Winner || Claim.Priority > Winner->Priority || (Claim.Priority == Winner->Priority &&
				(Winner->SectionKey < Claim.SectionKey || (Claim.SectionKey == Winner->SectionKey && Claim.SequenceId > Winner->SequenceId))))
			{
				Winner = &Claim;
			}
		}
		if (!Winner)
		{
			if (ActiveSubtitleSection.IsValid()) { CurrentLine = FDialogueLine(); ClearLinePresentation(); }
			return;
		}
		if (ActiveSubtitleSection == Winner->Handle && bSequenceSubtitlePresented) { return; }
		// Presentation callbacks may cancel playback and empty the claim array.
		FSubtitleSectionClaim Selected = *Winner;
		bool bSpeakerResolved = true;
		if (!Selected.Subtitle.SequenceSpeakerId.IsNone())
		{
			const auto* Speaker = Selected.SequenceId == MovieSceneSequenceID::Root.GetInternalValue()
				? SequenceSpeakerPlan.FindByPredicate([&Selected](const auto& Entry) { return Entry.Id == Selected.Subtitle.SequenceSpeakerId; })
				: nullptr;
			bSpeakerResolved = Speaker != nullptr;
			if (Speaker) { Selected.Subtitle.SpeakerGuid = Speaker->SpeakerGuid; }
			else
			{
				LastDiagnostic = FString::Printf(TEXT("Sequence subtitle Speaker ID '%s' has no root Play Sequence assignment."),
					*Selected.Subtitle.SequenceSpeakerId.ToString());
			}
		}
		if (bSpeakerResolved && PresentSequenceSubtitle(SequencePlayer, Selected.Subtitle))
		{
			ActiveSubtitleSection = Selected.Handle;
			return;
		}
		if (Generation != Request || !IsSequenceSubtitleSource(SequencePlayer)) { return; }
		for (auto& Claim : SubtitleSections) { if (Claim.Handle == Selected.Handle) { Claim.bRejected = true; } }
	}
}
