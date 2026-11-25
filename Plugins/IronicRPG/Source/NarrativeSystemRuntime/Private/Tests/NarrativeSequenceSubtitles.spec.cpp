// Copyright Ironic Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Tests/NarrativeSequenceSubtitleTestTypes.h"
#include "Tests/NarrativeRuntimeTestTypes.h"
#include "Nodes/NarrativeCutsceneNodeInfo.h"
#include "Nodes/NarrativeDialogueNodeInfo.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "LevelSequenceActor.h"
#include "LevelSequencePlayer.h"
#include "MovieScene.h"
#include "Tracks/MovieSceneEventTrack.h"
#include "Sections/MovieSceneEventTriggerSection.h"
#include "Misc/AutomationTest.h"
#include "NativeGameplayTags.h"
#include "Narrative/Sequence/MovieSceneDialogueSubtitleTrack.h"
#include "Narrative/Sequence/NarrativeSequenceSpeakers.h"
#include "Tracks/MovieSceneSubTrack.h"
#include "Sections/MovieSceneSubSection.h"
#include "UObject/StrongObjectPtr.h"

namespace SequenceSubtitleTests
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(SubtitleTag, "Narrative.Test.Sequence.Subtitle");

	struct FFixture
	{
		TStrongObjectPtr<UNarrativeRuntimeGraph> Graph{ NewObject<UNarrativeRuntimeGraph>() };
		TStrongObjectPtr<UNarrativeRuntimeGraph> Previous{ GetDefault<UNarrativeRuntimeTestDialogue>()->TestGraph };
		TStrongObjectPtr<UNarrativeRuntimeObserver> Observer{ NewObject<UNarrativeRuntimeObserver>() };
		TStrongObjectPtr<UNarrativeSubtitleTestSequence> Sequence{ NewObject<UNarrativeSubtitleTestSequence>() };
		UWorld* World = nullptr;
		APlayerController* Controller = nullptr;
		UNarrativeSystemComponent* Component = nullptr;

		FFixture()
		{
			World = UWorld::CreateWorld(EWorldType::Game, false);
			GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
			Controller = World->SpawnActor<APlayerController>();
			Component = NewObject<UNarrativeSystemComponent>(Controller);
			Controller->AddInstanceComponent(Component);
			Component->RegisterComponent();
			Observer->Component = Component;
			Component->OnLinePresented.AddDynamic(Observer.Get(), &UNarrativeRuntimeObserver::Line);
			Component->OnLinePresentationCleared.AddDynamic(Observer.Get(), &UNarrativeRuntimeObserver::LineCleared);
			Component->OnDialogueEnded.AddDynamic(Observer.Get(), &UNarrativeRuntimeObserver::Ended);
			Sequence->Initialize();
			Sequence->GetMovieScene()->SetTickResolutionDirectly(FFrameRate(24, 1));
			Sequence->GetMovieScene()->SetDisplayRate(FFrameRate(24, 1));
			Sequence->GetMovieScene()->SetPlaybackRange(0, 24);
			GetMutableDefault<UNarrativeRuntimeTestDialogue>()->TestGraph = Graph.Get();
			Graph->EntryNode = Add(nullptr);
			auto* Info = NewObject<UNarrativeCutsceneNodeInfo>();
			Info->Cutscene = Sequence.Get();
			auto* Cut = Add(Info);
			Graph->EntryNode->OutputPins[0]->Connection = Cut->InputPin;
			auto* After = NewObject<UNarrativeDialogueNodeInfo>();
			After->DialogueLine.DialogueText = FText::FromString(TEXT("after sequence"));
			Cut->OutputPins[0]->Connection = Add(After)->InputPin;
		}

		~FFixture()
		{
			Observer->OnLine = nullptr;
			Observer->OnCleared = nullptr;
			Component->StopDialogue();
			GetMutableDefault<UNarrativeRuntimeTestDialogue>()->TestGraph = Previous.Get();
			World->SetBegunPlay(false);
			World->DestroyWorld(false);
			GEngine->DestroyWorldContext(World);
		}

		UNarrativeRuntimeNode* Add(UNarrativeNodeInfo* Info)
		{
			auto* Node = NewObject<UNarrativeRuntimeNode>(Graph.Get());
			Node->NodeGuid = FGuid::NewGuid();
			Node->NodeInfo = Info;
			if (Info)
			{
				Info->Rename(nullptr, Node, REN_DontCreateRedirectors | REN_NonTransactional);
				Node->InputPin = NewObject<UNarrativeRuntimePin>(Node);
				Node->InputPin->Parent = Node;
			}
			auto* Output = NewObject<UNarrativeRuntimePin>(Node);
			Output->Parent = Node;
			Node->OutputPins.Add(Output);
			Graph->Nodes.Add(Node);
			return Node;
		}

		bool Begin(const FDialogueStartContext& Context = {})
		{
			return Component->BeginDialogueWithContext(UNarrativeRuntimeTestDialogue::StaticClass(), Context);
		}
		ULevelSequencePlayer* Player() const { return Component->GetActiveSequencePlayer(); }
		FDialogueSequenceSubtitle Request(const TCHAR* Text = TEXT("sequence {Score}")) const
		{
			FDialogueSequenceSubtitle Result;
			Result.SubtitleId = TEXT("A");
			Result.Text = FText::FromString(Text);
			Result.SpeakerName = FText::FromString(TEXT("Narrator"));
			Result.PresentationTag = SubtitleTag;
			return Result;
		}
		void Seek(int32 Frame) const
		{
			Player()->SetPlaybackPosition(FMovieSceneSequencePlaybackParams(FFrameTime(Frame), EUpdatePositionMethod::Play));
		}
		void Finish() const
		{
			TStrongObjectPtr<ULevelSequencePlayer> Active(Player());
			for (int32 Index = 0; Index < 30 && Component->GetActiveSequencePlayer(); ++Index) { Active->Update(0.1f); }
		}
	};
}
using namespace SequenceSubtitleTests;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSequenceSubtitlePresentationTest, "IronicRPG.Narrative.Sequence.SubtitlePresentationAndSpeaker",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSequenceSubtitlePresentationTest::RunTest(const FString&)
{
	FFixture F;
	const FGuid SpeakerGuid = FGuid::NewGuid();
	AActor* Speaker = F.World->SpawnActor<AActor>();
	FDialogueStartContext Context;
	Context.SpeakerActors.Add(SpeakerGuid, Speaker);
	TestTrue(TEXT("Begin sequence through Narrative"), F.Begin(Context));
	FSpeakerData Participant;
	Participant.SpeakerGuid = SpeakerGuid;
	Participant.SpeakerSource = ESpeakerSource::LiteralName;
	Participant.SpeakerName = FText::FromString(TEXT("Guide"));
	F.Component->GetActiveDialogue()->Speakers.Add(Participant);
	CastChecked<UNarrativeRuntimeTestDialogue>(F.Component->GetActiveDialogue())->Score = 42;
	F.Observer->bAdvanceInCallback = true;
	F.Component->SetAdvanceMode(EDialogueAdvanceMode::Auto);
	FDialogueSequenceSubtitle Request = F.Request();
	Request.SpeakerGuid = SpeakerGuid;
	Request.SpeakerName = FText::GetEmpty();
	TestTrue(TEXT("Present a subtitle from its exact player"), UNarrativeSequenceLibrary::ShowDialogueSubtitle(F.Player(), Request));
	TestEqual(TEXT("Speaker display resolves from Dialogue"), F.Observer->LastSpeakerName.ToString(), FString(TEXT("Guide")));
	TestEqual(TEXT("Text variables use the active Dialogue"), F.Component->GetCurrentLine().DialogueText.ToString(), FString(TEXT("sequence 42")));
	TestEqual(TEXT("Speaker actor is available during the presentation callback"), F.Observer->ObservedSpeaker.Get(), Speaker);
	TestEqual(TEXT("Current speaker identity matches"), F.Component->GetCurrentSpeakerGuid(), SpeakerGuid);
	TestEqual(TEXT("Presentation tag supports the existing widget resolver"), F.Component->GetCurrentPresentationTag(), SubtitleTag.GetTag());
	TestTrue(TEXT("Presenter can distinguish sequence subtitles"), F.Component->IsSequenceSubtitleShowing());
	TestTrue(TEXT("Subtitle payload never duplicates sequence audio"), F.Observer->LastPresentedLine.DialogueSound.IsNull());
	TestFalse(TEXT("No line-completion wait can attach to a sequence subtitle"),
		F.Component->BeginLinePresentation(F.Component->GetLinePresentationToken(), true, true));
	TestFalse(TEXT("Manual advance cannot move the Graph during a sequence"), F.Component->AdvanceDialogue());
	TestEqual(TEXT("Presentation does not change playback state"), F.Component->GetPlaybackState(), ENarrativePlaybackState::PlayingCutscene);
	Request.SubtitleId = TEXT("B");
	Request.SpeakerGuid.Invalidate();
	Request.SpeakerName = FText::FromString(TEXT("Narrator"));
	TestTrue(TEXT("Replace the subtitle without advancing Graph"), UNarrativeSequenceLibrary::ShowDialogueSubtitle(F.Player(), Request));
	TestEqual(TEXT("Replacement clears the prior presentation exactly once"), F.Observer->ClearedCount, 1);
	TestFalse(TEXT("A delayed clear for A cannot erase B"), UNarrativeSequenceLibrary::ClearDialogueSubtitle(F.Player(), TEXT("A")));
	TestTrue(TEXT("Matching clear hides B"), UNarrativeSequenceLibrary::ClearDialogueSubtitle(F.Player(), TEXT("B")));
	TestFalse(TEXT("Cleared subtitle is no longer queryable"), F.Component->IsSequenceSubtitleShowing());
	TestTrue(TEXT("Cleared text is empty"), F.Component->GetCurrentLine().DialogueText.IsEmpty());
	TestEqual(TEXT("Subtitle requests do not end the Dialogue"), F.Observer->EndCount, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSequenceSubtitleOwnershipTest, "IronicRPG.Narrative.Sequence.SubtitleOwnershipAndValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSequenceSubtitleOwnershipTest::RunTest(const FString&)
{
	FFixture F;
	TestTrue(TEXT("Start"), F.Begin());
	FDialogueSequenceSubtitle Request = F.Request(TEXT("original"));
	TestTrue(TEXT("Initial subtitle"), UNarrativeSequenceLibrary::ShowDialogueSubtitle(F.Player(), Request));
	Request.SpeakerGuid = FGuid::NewGuid();
	TestFalse(TEXT("Unknown explicit participant is rejected"), UNarrativeSequenceLibrary::ShowDialogueSubtitle(F.Player(), Request));
	TestEqual(TEXT("Invalid request preserves visible text"), F.Component->GetCurrentLine().DialogueText.ToString(), FString(TEXT("original")));
	Request.SpeakerGuid.Invalidate();
	Request.Text = FText::GetEmpty();
	TestFalse(TEXT("Empty show is not an implicit clear"), UNarrativeSequenceLibrary::ShowDialogueSubtitle(F.Player(), Request));
	FSpeakerData Character;
	Character.SpeakerGuid = FGuid::NewGuid();
	Character.SpeakerSource = ESpeakerSource::CharacterId;
	Character.SpeakerId = FRPGId(TEXT("sequence-test-character"));
	F.Component->GetActiveDialogue()->Speakers.Add(Character);
	Request = F.Request(TEXT("Character request"));
	Request.SpeakerId = Character.SpeakerId;
	TestTrue(TEXT("A Character ID resolves its unique Dialogue participant without a bound actor"),
		UNarrativeSequenceLibrary::ShowDialogueSubtitle(F.Player(), Request));
	TestEqual(TEXT("Character ID resolution retains participant identity"), F.Component->GetCurrentSpeakerGuid(), Character.SpeakerGuid);
	FSpeakerData Duplicate = Character;
	Duplicate.SpeakerGuid = FGuid::NewGuid();
	F.Component->GetActiveDialogue()->Speakers.Add(Duplicate);
	TestFalse(TEXT("A shared Character ID cannot silently pick one participant"),
		UNarrativeSequenceLibrary::ShowDialogueSubtitle(F.Player(), Request));
	Request.SpeakerGuid = Character.SpeakerGuid;
	TestTrue(TEXT("An explicit Guid disambiguates a shared Character ID"), UNarrativeSequenceLibrary::ShowDialogueSubtitle(F.Player(), Request));
	Request = F.Request(TEXT("foreign"));
	ALevelSequenceActor* ForeignActor = nullptr;
	ULevelSequencePlayer* Foreign = ULevelSequencePlayer::CreateLevelSequencePlayer(F.World, F.Sequence.Get(), {}, ForeignActor);
	ForeignActor->SetOwner(F.Controller);
	Foreign->Play();
	TestFalse(TEXT("Another player on the same Controller cannot overwrite text"), UNarrativeSequenceLibrary::ShowDialogueSubtitle(Foreign, Request));
	TestFalse(TEXT("Another player cannot clear text"), UNarrativeSequenceLibrary::ClearDialogueSubtitle(Foreign));
	Foreign->Stop();
	ForeignActor->Destroy();
	TStrongObjectPtr<ULevelSequencePlayer> Old(F.Player());
	const int32 BeforeCancel = F.Observer->ClearedCount;
	F.Component->StopDialogue();
	TestEqual(TEXT("Cancellation clears the subtitle"), F.Observer->ClearedCount, BeforeCancel + 1);
	TestTrue(TEXT("A new session can begin"), F.Begin());
	TestFalse(TEXT("A retained old player cannot overwrite the new session"), UNarrativeSequenceLibrary::ShowDialogueSubtitle(Old.Get(), Request));
	TestFalse(TEXT("A retained old player cannot clear the new session"), UNarrativeSequenceLibrary::ClearDialogueSubtitle(Old.Get()));
	TestFalse(TEXT("An arbitrary World context cannot select a random player"), UNarrativeSequenceLibrary::ShowDialogueSubtitle(F.World, Request));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSequenceSubtitleEventTrackTest, "IronicRPG.Narrative.Sequence.RealEventTrackSubtitles",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSequenceSubtitleEventTrackTest::RunTest(const FString&)
{
	FFixture F;
	auto* Track = F.Sequence->GetMovieScene()->AddTrack<UMovieSceneEventTrack>();
	Track->bFireEventsWhenBackwards = false;
	auto* Section = NewObject<UMovieSceneEventTriggerSection>(Track);
	Section->SetRange(TRange<FFrameNumber>(0, 24));
	Track->AddSection(*Section);
	const TArray<FName> Endpoints{ TEXT("First"), TEXT("Second"), TEXT("ClearFirst"), TEXT("ClearSecond"), TEXT("First") };
	const TArray<int32> Times{ 1, 3, 4, 5, 7 };
	for (int32 Index = 0; Index < Times.Num(); ++Index)
	{
		FMovieSceneEvent Event;
		Event.Ptrs.Function = UNarrativeSubtitleTestDirector::StaticClass()->FindFunctionByName(Endpoints[Index]);
		Section->EventChannel.GetData().AddKey(FFrameNumber(Times[Index]), Event);
	}
	TestTrue(TEXT("Start a real Sequence with Event Track endpoints"), F.Begin());
	F.Seek(2);
	TestEqual(TEXT("First key invokes its Director and presents text"),
		F.Component->GetCurrentLine().DialogueText.ToString(), FString(TEXT("First event subtitle")));
	TestEqual(TEXT("First key requests its speaker"), F.Observer->LastSpeakerName.ToString(), FString(TEXT("Guide")));
	F.Seek(4);
	TestEqual(TEXT("New text survives the old key's clear"), F.Component->GetSequenceSubtitleId(), FName(TEXT("B")));
	F.Seek(6);
	TestFalse(TEXT("Matching clear key hides the subtitle"), F.Component->IsSequenceSubtitleShowing());
	F.Seek(8);
	TestTrue(TEXT("A later key can show text again"), F.Component->IsSequenceSubtitleShowing());
	F.Finish();
	TestEqual(TEXT("Natural completion advances to the next Dialogue node"),
		F.Component->GetCurrentLine().DialogueText.ToString(), FString(TEXT("after sequence")));
	TestFalse(TEXT("Natural completion clears sequence presentation state"), F.Component->IsSequenceSubtitleShowing());
	TestEqual(TEXT("Each request and the following line is presented once"), F.Observer->LineCount, 4);
	F.Component->StopDialogue();
	F.Observer->OnLine = [&F]() { F.Component->StopDialogue(); };
	TestTrue(TEXT("Restart the real Event Track for callback cancellation"), F.Begin());
	TStrongObjectPtr<ULevelSequencePlayer> Active(F.Player());
	F.Seek(2);
	TestFalse(TEXT("A real event callback can cancel without leaving subtitle or playback state"), F.Component->IsDialogueActive());
	TestFalse(TEXT("Event cancellation clears its presentation"), F.Component->IsSequenceSubtitleShowing());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSequenceSubtitleReentryTest, "IronicRPG.Narrative.Sequence.SubtitleCancellationReentryAndEndPlay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSequenceSubtitleReentryTest::RunTest(const FString&)
{
	FFixture F;
	TestTrue(TEXT("Start"), F.Begin());
	bool bRestarted = true;
	F.Observer->OnLine = [&F, &bRestarted]() { F.Component->StopDialogue(); bRestarted = F.Begin(); };
	TestFalse(TEXT("A cancelled presentation cannot continue writing state"),
		UNarrativeSequenceLibrary::ShowDialogueSubtitle(F.Player(), F.Request()));
	TestFalse(TEXT("The presentation callback cannot synchronously start a second session"), bRestarted);
	TestFalse(TEXT("Cancelled subtitle state is clear"), F.Component->IsSequenceSubtitleShowing());
	F.Observer->OnLine = nullptr;
	TestTrue(TEXT("Restart after callback returns"), F.Begin());
	TestTrue(TEXT("Show before natural completion"), UNarrativeSequenceLibrary::ShowDialogueSubtitle(F.Player(), F.Request()));
	const int32 Before = F.Observer->LineCount;
	F.Observer->OnCleared = [&F]() { F.Component->StopDialogue(); };
	F.Finish();
	TestEqual(TEXT("Cancellation during clear prevents following the old Graph output"), F.Observer->LineCount, Before);
	TestEqual(TEXT("Cancellation during clear ends the Dialogue"), F.Observer->LastReason, ENarrativeEndReason::Cancelled);
	F.Observer->OnCleared = nullptr;
	F.World->SetBegunPlay(true);
	F.Controller->DispatchBeginPlay();
	TestTrue(TEXT("Start on a begun-play owner"), F.Begin());
	TestTrue(TEXT("Show before EndPlay"), UNarrativeSequenceLibrary::ShowDialogueSubtitle(F.Player(), F.Request()));
	F.Component->DestroyComponent();
	TestFalse(TEXT("EndPlay clears sequence subtitle state"), F.Component->IsSequenceSubtitleShowing());
	TestFalse(TEXT("EndPlay releases the sequence player"), IsValid(F.Component->GetActiveSequencePlayer()));
	return true;
}

namespace SequenceSubtitleTests
{
	UMovieSceneDialogueSubtitleSection* Clip(ULevelSequence* Sequence, int32 Start, int32 End, const TCHAR* Text, int32 Priority = 0)
	{
		auto* Movie = Sequence->GetMovieScene();
		auto* Track = Movie->FindTrack<UMovieSceneDialogueSubtitleTrack>();
		if (!Track) { Track = Movie->AddTrack<UMovieSceneDialogueSubtitleTrack>(); }
		auto* Section = CastChecked<UMovieSceneDialogueSubtitleSection>(Track->CreateNewSection());
		Section->SetRange(TRange<FFrameNumber>(Start, End));
		Section->Subtitle.Text = FText::FromString(Text);
		Section->Subtitle.SpeakerName = FText::FromString(TEXT("Section speaker"));
		Section->Subtitle.SubtitleId = TEXT("shared authored id");
		Section->Priority = Priority;
		Track->AddSection(*Section);
		return Section;
	}

	void Jump(FFixture& F, int32 Frame)
	{
		F.Player()->SetPlaybackPosition(FMovieSceneSequencePlaybackParams(FFrameTime(Frame), EUpdatePositionMethod::Jump));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSubtitleSectionStateTest, "IronicRPG.Narrative.Sequence.Sections.SeekPauseAndRange",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSubtitleSectionStateTest::RunTest(const FString&)
{
	FFixture F;
	Clip(F.Sequence.Get(), 6, 12, TEXT("inside section"));
	TestTrue(TEXT("Start sequence"), F.Begin());
	TestEqual(TEXT("The subtitle is absent before its section"), F.Observer->LineCount, 0);
	Jump(F, 8);
	TestEqual(TEXT("Jumping directly into a clip presents its subtitle"),
		F.Component->GetCurrentLine().DialogueText.ToString(), FString(TEXT("inside section")));
	TestEqual(TEXT("The section provides its speaker"), F.Observer->LastSpeakerName.ToString(), FString(TEXT("Section speaker")));
	Jump(F, 9);
	F.Player()->Pause();
	Jump(F, 10);
	TestEqual(TEXT("Repeated evaluation and paused seeking do not restart the subtitle"), F.Observer->LineCount, 1);
	TestTrue(TEXT("Pause keeps the active subtitle"), F.Component->IsSequenceSubtitleShowing());
	Jump(F, 12);
	TestFalse(TEXT("The exclusive upper bound clears the subtitle"), F.Component->IsSequenceSubtitleShowing());
	TestEqual(TEXT("Leaving clears exactly once"), F.Observer->ClearedCount, 1);
	Jump(F, 7);
	TestEqual(TEXT("Seeking backward into a section creates a new presentation"), F.Observer->LineCount, 2);
	Jump(F, 5);
	TestFalse(TEXT("Seeking before the section clears its state"), F.Component->IsSequenceSubtitleShowing());
	TestEqual(TEXT("Subtitle state never commits the Narrative graph"), F.Component->GetPlaybackState(), ENarrativePlaybackState::PlayingCutscene);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSubtitleSectionLocalSpeakerTest, "IronicRPG.Narrative.Sequence.Sections.LocalSpeakerId",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSubtitleSectionLocalSpeakerTest::RunTest(const FString&)
{
	FFixture F;
	const FName Id(TEXT("Radio"));
	auto* Table = UNarrativeSequenceSpeakers::FindOrCreate(*F.Sequence);
	Table->Bindings.Add(Id, FGuid());
	Table->Bindings.Add(TEXT("Unused"), FGuid());
	auto* Section = Clip(F.Sequence.Get(), 6, 12, TEXT("Incoming transmission"));
	Section->Subtitle.SequenceSpeakerId = Id;
	Section->Subtitle.SpeakerName = FText::GetEmpty();
	auto* Cut = F.Graph->EntryNode->OutputPins[0]->Connection->Parent;
	auto* Info = CastChecked<UNarrativeCutsceneNodeInfo>(Cut->NodeInfo);
	const auto Ids = Info->GetSpeakerSlotNames();
	TestTrue(TEXT("A subtitle-only ID is required and an unused ID is ignored"), Ids.Num() == 1 && Ids[0] == Id);

	auto* Intro = NewObject<UNarrativeDialogueNodeInfo>();
	Intro->DialogueLine.DialogueText = FText::FromString(TEXT("Connecting"));
	auto* IntroNode = F.Add(Intro);
	F.Graph->EntryNode->OutputPins[0]->Connection = IntroNode->InputPin;
	IntroNode->OutputPins[0]->Connection = Cut->InputPin;
	const FGuid SpeakerGuid = FGuid::NewGuid();
	Info->SpeakerAssignments.Add(Id, SpeakerGuid);
	if (!TestTrue(TEXT("Dialogue starts before the sequence"), F.Begin())) { return false; }
	auto& Speaker = F.Component->GetActiveDialogue()->Speakers.AddDefaulted_GetRef();
	Speaker.SpeakerGuid = SpeakerGuid;
	Speaker.SpeakerSource = ESpeakerSource::LiteralName;
	Speaker.SpeakerName = FText::FromString(TEXT("Dispatcher"));
	F.Component->AdvanceDialogue();
	if (!TestNotNull(TEXT("The sequence plays with a subtitle-only ID"), F.Player())) { return false; }
	Jump(F, 8);
	TestEqual(TEXT("The local ID selects the participant"), F.Component->GetCurrentSpeakerGuid(), SpeakerGuid);
	TestEqual(TEXT("Subtitle displays the selected Dialogue speaker's name"), F.Observer->LastSpeakerName.ToString(), FString(TEXT("Dispatcher")));
	TestNull(TEXT("A subtitle-only ID does not require an Actor"), F.Component->GetSpeakerActor(SpeakerGuid));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDeletedSubtitleSpeakerTest, "IronicRPG.Narrative.Sequence.Sections.DeletedSpeakerReferences",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDeletedSubtitleSpeakerTest::RunTest(const FString&)
{
	for (const bool bLegacyTag : { false, true })
	{
		FFixture F;
		const FName Id(TEXT("Radio"));
		auto* Scene = F.Sequence->GetMovieScene();
		const FGuid Binding = Scene->AddSpawnable(TEXT("Radio"), *GetMutableDefault<AActor>());
		if (bLegacyTag)
		{
			Scene->TagBinding(TEXT("Speaker.Radio"), UE::MovieScene::FFixedObjectBindingID(Binding, MovieSceneSequenceID::Root));
		}
		else
		{
			UNarrativeSequenceSpeakers::FindOrCreate(*F.Sequence)->Bindings.Add(Id, Binding);
		}
		auto* Section = Clip(F.Sequence.Get(), 6, 12, TEXT("Deleted transmission"));
		Section->Subtitle.SequenceSpeakerId = Id;
		auto* Info = CastChecked<UNarrativeCutsceneNodeInfo>(F.Graph->EntryNode->OutputPins[0]->Connection->Parent->NodeInfo);
		Info->SpeakerAssignments.Add(Id, FGuid::NewGuid());
		TestTrue(TEXT("The authored speaker is initially listed"), Info->GetSpeakerSlotNames().Contains(Id));
		Scene->RemoveSpawnable(Binding);
		TestTrue(TEXT("A surviving subtitle still references the ID after the Actor binding is deleted"), Info->GetSpeakerSlotNames().Contains(Id));
		auto* Track = Scene->FindTrack<UMovieSceneDialogueSubtitleTrack>();
		Track->RemoveSection(*Section);
		TestTrue(TEXT("Deleting the last reference removes the required slot"), Info->GetSpeakerSlotNames().IsEmpty());
		if (!TestTrue(TEXT("The next playback ignores the stale assignment and begins"), F.Begin()) ||
			!TestNotNull(TEXT("The Sequence plays after the deletions"), F.Player())) { return false; }
		Jump(F, 8);
		TestFalse(TEXT("Deleted subtitle cannot present"), F.Component->IsSequenceSubtitleShowing());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSubtitleSectionOverlapTest, "IronicRPG.Narrative.Sequence.Sections.PriorityAndAdjacentClips",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSubtitleSectionOverlapTest::RunTest(const FString&)
{
	FFixture F;
	Clip(F.Sequence.Get(), 2, 20, TEXT("base"));
	Clip(F.Sequence.Get(), 6, 12, TEXT("priority"), 5);
	Clip(F.Sequence.Get(), 7, 10, TEXT("late lower priority"), -5);
	Clip(F.Sequence.Get(), 20, 23, TEXT("adjacent"));
	TestTrue(TEXT("Start"), F.Begin());
	Jump(F, 3);
	TestEqual(TEXT("Base clip presents once"), F.Observer->LineCount, 1);
	Jump(F, 8);
	TestEqual(TEXT("Priority wins after all overlapping sections evaluate"),
		F.Component->GetCurrentLine().DialogueText.ToString(), FString(TEXT("priority")));
	Jump(F, 9);
	TestEqual(TEXT("Overlap does not alternate or resend text each evaluation"), F.Observer->LineCount, 2);
	TestFalse(TEXT("A legacy clear cannot remove a section-owned subtitle"), UNarrativeSequenceLibrary::ClearDialogueSubtitle(F.Player()));
	TestFalse(TEXT("A legacy show cannot replace active section state"), UNarrativeSequenceLibrary::ShowDialogueSubtitle(F.Player(), F.Request()));
	Jump(F, 13);
	TestEqual(TEXT("The lower priority clip resumes while still active"), F.Component->GetCurrentLine().DialogueText.ToString(), FString(TEXT("base")));
	TestEqual(TEXT("Resuming presents only the selected clip"), F.Observer->LineCount, 3);
	Jump(F, 20);
	TestEqual(TEXT("An adjacent clip survives the old clip's teardown"),
		F.Component->GetCurrentLine().DialogueText.ToString(), FString(TEXT("adjacent")));
	TestEqual(TEXT("The adjacent transition sends one new presentation"), F.Observer->LineCount, 4);
	Jump(F, 23);
	TestFalse(TEXT("No section leaves stale text in the gap"), F.Component->IsSequenceSubtitleShowing());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSubtitleSectionSubsequenceTest, "IronicRPG.Narrative.Sequence.Sections.ReusedSubsequence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSubtitleSectionSubsequenceTest::RunTest(const FString&)
{
	FFixture F;
	TStrongObjectPtr<ULevelSequence> Child(NewObject<ULevelSequence>());
	Child->Initialize();
	Child->GetMovieScene()->SetTickResolutionDirectly(FFrameRate(24, 1));
	Child->GetMovieScene()->SetDisplayRate(FFrameRate(24, 1));
	Child->GetMovieScene()->SetPlaybackRange(0, 8);
	Clip(Child.Get(), 0, 4, TEXT("child"));
	auto* SubTrack = F.Sequence->GetMovieScene()->AddTrack<UMovieSceneSubTrack>();
	SubTrack->AddSequence(Child.Get(), 4, 8);
	SubTrack->AddSequence(Child.Get(), 12, 8);
	TestTrue(TEXT("Start a root containing the same child twice"), F.Begin());
	Jump(F, 5);
	TestEqual(TEXT("The child's clip resolves the owning root Narrative player"),
		F.Component->GetCurrentLine().DialogueText.ToString(), FString(TEXT("child")));
	Jump(F, 13);
	TestTrue(TEXT("The next instance survives teardown of the first instance"), F.Component->IsSequenceSubtitleShowing());
	TestEqual(TEXT("Each instance has its own presentation lifetime"), F.Observer->LineCount, 2);
	Jump(F, 17);
	TestFalse(TEXT("Leaving the second child releases its own state"), F.Component->IsSequenceSubtitleShowing());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSubtitleSectionCleanupTest, "IronicRPG.Narrative.Sequence.Sections.FinishCancelAndInvalidData",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSubtitleSectionCleanupTest::RunTest(const FString&)
{
	FFixture F;
	Clip(F.Sequence.Get(), 0, 24, TEXT("valid"));
	auto* Invalid = Clip(F.Sequence.Get(), 4, 8, TEXT("invalid participant"), 10);
	Invalid->Subtitle.SpeakerGuid = FGuid::NewGuid();
	TestTrue(TEXT("Start"), F.Begin());
	Jump(F, 2);
	const int32 Before = F.Observer->LineCount;
	Jump(F, 5);
	TestEqual(TEXT("Invalid higher priority content does not destroy valid underlying text"),
		F.Component->GetCurrentLine().DialogueText.ToString(), FString(TEXT("valid")));
	Jump(F, 6);
	TestEqual(TEXT("Rejected content does not repeatedly re-present the current clip"), F.Observer->LineCount, Before);
	F.Finish();
	TestEqual(TEXT("Natural finish returns to normal dialogue"),
		F.Component->GetCurrentLine().DialogueText.ToString(), FString(TEXT("after sequence")));
	TestFalse(TEXT("Normal dialogue is not marked as a sequence subtitle"), F.Component->IsSequenceSubtitleShowing());
	F.Component->StopDialogue();
	TestTrue(TEXT("Restart"), F.Begin());
	Jump(F, 2);
	F.Player()->Stop();
	FTSTicker::GetCoreTicker().Tick(0);
	TestFalse(TEXT("External stop clears section state during cancellation"), F.Component->IsSequenceSubtitleShowing());
	TestFalse(TEXT("External stop settles the owning Dialogue"), F.Component->IsDialogueActive());
	F.Observer->OnLine = [&F]() { F.Component->StopDialogue(); };
	TestTrue(TEXT("Restart for cancellation from the section's presentation callback"), F.Begin());
	TestFalse(TEXT("The section's entry callback can cancel the owning Dialogue"), F.Component->IsDialogueActive());
	TestFalse(TEXT("A callback cannot leave section state behind"), F.Component->IsSequenceSubtitleShowing());
	return true;
}

#endif
