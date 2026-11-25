// Copyright Ironic Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Sequence/DialogueSubtitleTrackEditor.h"
#include "Narrative/Sequence/MovieSceneDialogueSubtitleTrack.h"
#include "ISequencerModule.h"
#include "ISequencerSection.h"
#include "LevelSequence.h"
#include "MovieScene.h"
#include "Editor.h"
#include "UObject/StrongObjectPtr.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDialogueSubtitleSectionAuthoringTest, "IronicRPG.Narrative.Editor.SubtitleSectionAuthoringUndo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDialogueSubtitleSectionAuthoringTest::RunTest(const FString&)
{
	TStrongObjectPtr<ULevelSequence> Sequence(NewObject<ULevelSequence>(GetTransientPackage(), NAME_None, RF_Transactional));
	Sequence->Initialize();
	Sequence->GetMovieScene()->SetFlags(RF_Transactional);
	Sequence->GetMovieScene()->SetTickResolutionDirectly(FFrameRate(24, 1));
	Sequence->GetMovieScene()->SetPlaybackRange(0, 240);
	FSequencerInitParams Params;
	Params.RootSequence = Sequence.Get();
	Params.ViewParams.UniqueName = TEXT("NarrativeSubtitleSectionAutomation");
	TSharedRef<ISequencer> Sequencer = FModuleManager::LoadModuleChecked<ISequencerModule>(TEXT("Sequencer")).CreateSequencer(Params);
	TSharedRef<FDialogueSubtitleTrackEditor> Editor = MakeShared<FDialogueSubtitleTrackEditor>(Sequencer);
	Editor->AddSubtitleTrack();
	auto* Track = Sequence->GetMovieScene()->FindTrack<UMovieSceneDialogueSubtitleTrack>();
	if (!TestNotNull(TEXT("The actual Add Track action creates a native subtitle track"), Track)) { Sequencer->Close(); return false; }
	TestEqual(TEXT("The new track includes one editable clip"), Track->GetAllSections().Num(), 1);
	auto* Section = CastChecked<UMovieSceneDialogueSubtitleSection>(Track->GetAllSections()[0]);
	TestEqual(TEXT("Default clip duration is three seconds"), Section->GetRange().Size<FFrameNumber>().Value, 72);
	const TSharedRef<ISequencerSection> UI = Editor->MakeSectionInterface(*Section, *Track, FGuid());
	Section->Subtitle.SpeakerName = FText::FromString(TEXT("Guide"));
	Section->Subtitle.Text = FText::FromString(TEXT("Look over there"));
	TestTrue(TEXT("Clip title shows the speaker and text"), UI->GetSectionTitle().ToString().Contains(TEXT("Guide: Look over there")));
	Editor->AddSubtitleClip(Track);
	TestEqual(TEXT("The track's add action creates another clip"), Track->GetAllSections().Num(), 2);
	TestFalse(TEXT("Default placement avoids an accidental overlap"),
		Track->GetAllSections()[0]->GetRange().Overlaps(Track->GetAllSections()[1]->GetRange()));
	GEditor->UndoTransaction();
	TestEqual(TEXT("One Undo removes exactly the added clip"), Track->GetAllSections().Num(), 1);
	GEditor->RedoTransaction();
	TestEqual(TEXT("One Redo restores the clip"), Track->GetAllSections().Num(), 2);
	Sequence->GetMovieScene()->SetReadOnly(true);
	Editor->AddSubtitleClip(Track);
	TestEqual(TEXT("Read-only scenes reject editing"), Track->GetAllSections().Num(), 2);
	Sequence->GetMovieScene()->SetReadOnly(false);
	Sequencer->Close();
	return true;
}

#endif
