// Copyright Ironic Studio. All Rights Reserved.

#include "Sequence/DialogueSubtitleTrackEditor.h"
#include "Sequence/DialogueSequenceSpeakerIdEditor.h"
#include "Narrative/Sequence/MovieSceneDialogueSubtitleTrack.h"
#include "LevelSequence.h"
#include "ISequencerSection.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Widgets/Input/SButton.h"
#include "Styling/AppStyle.h"

namespace
{
	class FDialogueSubtitleSectionUI : public FSequencerSection
	{
	public:
		explicit FDialogueSubtitleSectionUI(UMovieSceneSection& Section) : FSequencerSection(Section) {}
		virtual FText GetSectionTitle() const override
		{
			const auto* Section = Cast<UMovieSceneDialogueSubtitleSection>(WeakSection.Get());
			if (!Section) { return FText(); }
			const auto& Data = Section->Subtitle;
			const FText Name = !Data.SpeakerName.IsEmpty() ? Data.SpeakerName :
				(!Data.SequenceSpeakerId.IsNone() ? FText::FromName(Data.SequenceSpeakerId) : FText::FromString(Data.SpeakerId.ToString()));
			if (Data.Text.IsEmpty()) { return NSLOCTEXT("NarrativeSequence", "EmptySubtitle", "Empty Subtitle"); }
			return Name.IsEmpty() || Name.ToString() == TEXT("None") ? Data.Text :
				FText::Format(NSLOCTEXT("NarrativeSequence", "SubtitleSectionTitle", "{0}: {1}"), Name, Data.Text);
		}
	};
}

TSharedRef<ISequencerTrackEditor> FDialogueSubtitleTrackEditor::Create(TSharedRef<ISequencer> Sequencer)
{
	return MakeShared<FDialogueSubtitleTrackEditor>(Sequencer);
}

FText FDialogueSubtitleTrackEditor::GetDisplayName() const
{
	return NSLOCTEXT("NarrativeSequence", "SubtitleTrackEditor", "Dialogue Subtitles");
}

bool FDialogueSubtitleTrackEditor::SupportsType(TSubclassOf<UMovieSceneTrack> Type) const
{
	return Type == UMovieSceneDialogueSubtitleTrack::StaticClass();
}

bool FDialogueSubtitleTrackEditor::SupportsSequence(UMovieSceneSequence* Sequence) const { return Sequence && Sequence->IsA<ULevelSequence>(); }

void FDialogueSubtitleTrackEditor::BuildAddTrackMenu(FMenuBuilder& Menu)
{
	Menu.AddMenuEntry(GetDisplayName(), NSLOCTEXT("NarrativeSequence", "AddSubtitleTrackTip", "Add timed dialogue subtitle clips."),
		FSlateIcon(), FUIAction(FExecuteAction::CreateSP(this, &FDialogueSubtitleTrackEditor::AddSubtitleTrack),
			FCanExecuteAction::CreateSP(this, &FDialogueSubtitleTrackEditor::CanAddSubtitleTrack)));
}

void FDialogueSubtitleTrackEditor::BuildObjectBindingContextMenu(FMenuBuilder& Menu, const TArray<FGuid>& Bindings, const UClass*)
{
	const auto Sequencer = GetSequencer();
	if (Bindings.Num() != 1 || !Sequencer) { return; }
	if (auto* Sequence = Cast<ULevelSequence>(Sequencer->GetFocusedMovieSceneSequence()))
	{
		DialogueSequenceSpeakerIdEditor::AddBindingPicker(Menu, *Sequence, Bindings[0]);
	}
}

bool FDialogueSubtitleTrackEditor::CanAddSubtitleTrack() const
{
	const auto Sequencer = GetSequencer();
	UMovieSceneSequence* Sequence = Sequencer ? Sequencer->GetFocusedMovieSceneSequence() : nullptr;
	UMovieScene* Scene = Sequence ? Sequence->GetMovieScene() : nullptr;
	return Sequence && Sequence->IsA<ULevelSequence>() && Scene && !Scene->IsReadOnly() && !Scene->FindTrack<UMovieSceneDialogueSubtitleTrack>();
}

void FDialogueSubtitleTrackEditor::AddSubtitleTrack()
{
	if (!CanAddSubtitleTrack()) { return; }
	const FScopedTransaction Transaction(NSLOCTEXT("NarrativeSequence", "AddSubtitleTrackTransaction", "Add Dialogue Subtitles Track"));
	UMovieScene* Scene = GetFocusedMovieScene();
	Scene->Modify();
	auto* Track = Scene->AddTrack<UMovieSceneDialogueSubtitleTrack>();
	AddClipInternal(Track);
	GetSequencer()->OnAddTrack(Track, FGuid());
}

void FDialogueSubtitleTrackEditor::AddSubtitleClip(UMovieSceneTrack* Track)
{
	if (!Track || !SupportsType(Track->GetClass()) || !GetFocusedMovieScene() || GetFocusedMovieScene()->IsReadOnly()) { return; }
	const FScopedTransaction Transaction(NSLOCTEXT("NarrativeSequence", "AddSubtitleClipTransaction", "Add Dialogue Subtitle Clip"));
	AddClipInternal(Track);
}

void FDialogueSubtitleTrackEditor::AddClipInternal(UMovieSceneTrack* Track)
{
	if (!Track) { return; }
	Track->Modify();
	UMovieSceneSection* Section = Track->CreateNewSection();
	const int32 Duration = FMath::Max(1, GetFocusedMovieScene()->GetTickResolution().AsFrameNumber(3.0).Value);
	Section->InitialPlacement(Track->GetAllSections(), GetTimeForKey(), Duration, false);
	Track->AddSection(*Section);
	GetSequencer()->NotifyMovieSceneDataChanged(EMovieSceneDataChangeType::MovieSceneStructureItemAdded);
}

TSharedRef<ISequencerSection> FDialogueSubtitleTrackEditor::MakeSectionInterface(UMovieSceneSection& Section, UMovieSceneTrack&, FGuid)
{
	return MakeShared<FDialogueSubtitleSectionUI>(Section);
}

TSharedPtr<SWidget> FDialogueSubtitleTrackEditor::BuildOutlinerEditWidget(const FGuid&, UMovieSceneTrack* Track,
	const FBuildEditWidgetParams&)
{
	const TWeakPtr<FDialogueSubtitleTrackEditor> WeakThis = StaticCastSharedRef<FDialogueSubtitleTrackEditor>(AsShared());
	const TWeakObjectPtr<UMovieSceneTrack> WeakTrack(Track);
	return SNew(SButton).Text(FText::FromString(TEXT("+"))).ButtonStyle(FAppStyle::Get(), "HoverHintOnly")
		.ToolTipText(NSLOCTEXT("NarrativeSequence", "AddSubtitleClipTip", "Add a subtitle clip at the playhead or the next free position."))
		.OnClicked_Lambda([WeakThis, WeakTrack]()
		{
			if (const auto Editor = WeakThis.Pin()) { Editor->AddSubtitleClip(WeakTrack.Get()); }
			return FReply::Handled();
		});
}
