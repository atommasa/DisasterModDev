// Copyright Ironic Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Tests/NarrativeRuntimeTestTypes.h"
#include "NarrativeSequenceTestBindings.h"
#include "DialogueTrigger.h"
#include "Nodes/NarrativeCutsceneNodeInfo.h"
#include "Nodes/NarrativeDialogueNodeInfo.h"
#include "Nodes/NarrativeSetVariablesNodeInfo.h"
#include "Narrative/NarrativeSequenceLibrary.h"
#include "Narrative/Sequence/NarrativeSequenceMarks.h"
#include "Narrative/Sequence/MovieSceneDialogueSubtitleTrack.h"
#include "Narrative/Sequence/NarrativeSequenceSpeakers.h"
#include "Narrative/Sequence/NarrativeSequenceCameraBlend.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/PlayerCameraManager.h"
#include "Camera/RPGSpringArmComponent.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Character.h"
#include "Controllers/RPGAIController.h"
#include "Characters/BaseCharacter.h"
#include "Characters/EnemyGroup.h"
#include "Characters/Components/CombatComponent.h"
#include "Levels/RPGWorldSettings.h"
#include "Tests/EnemyGroupTestSupport.h"
#include "UObject/UnrealType.h"
#include "LevelSequence.h"
#include "LevelSequenceActor.h"
#include "LevelSequencePlayer.h"
#include "MovieScene.h"
#include "Bindings/MovieSceneSpawnableBinding.h"
#include "MovieSceneCommonHelpers.h"
#include "EntitySystem/MovieSceneEntitySystemRunner.h"
#include "Misc/AutomationTest.h"
#include "NativeGameplayTags.h"
#include "Sections/MovieSceneCameraCutSection.h"
#include "Sections/MovieScene3DTransformSection.h"
#include "Tracks/MovieScene3DTransformTrack.h"
#include "Channels/MovieSceneDoubleChannel.h"
#include "Tracks/MovieSceneSpawnTrack.h"
#include "Tracks/MovieSceneSubTrack.h"
#include "Sections/MovieSceneSubSection.h"
#include "Evaluation/MovieSceneSequenceHierarchy.h"
#include "Tracks/MovieSceneCameraCutTrack.h"
#include "UObject/StrongObjectPtr.h"

namespace SequenceMarkTests
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(ChoiceCameraTag, "Narrative.Test.Sequence.IdleChoiceCamera");
	struct FFixture
	{
		TStrongObjectPtr<UNarrativeRuntimeGraph> Graph{ NewObject<UNarrativeRuntimeGraph>() };
		TStrongObjectPtr<UNarrativeRuntimeGraph> Previous{ GetDefault<UNarrativeRuntimeTestDialogue>()->TestGraph };
		TStrongObjectPtr<UNarrativeRuntimeObserver> Observer{ NewObject<UNarrativeRuntimeObserver>() };
		TStrongObjectPtr<ULevelSequence> Sequence{ NewObject<ULevelSequence>() };
		TStrongObjectPtr<ULevelSequence> Next{ NewObject<ULevelSequence>() };
		TStrongObjectPtr<UGameInstance> Game;
		UWorld* World = nullptr;
		UNarrativeSystemComponent* Component = nullptr;
		UNarrativeCutsceneNodeInfo* Idle = nullptr;
		UNarrativeCutsceneNodeInfo* Replacement = nullptr;
		UNarrativePlayerOptionsNodeInfo* Options = nullptr;
		UNarrativeRuntimeNode* Cut = nullptr;
		UNarrativeRuntimeNode* Choice = nullptr;
		UNarrativeRuntimeNode* After = nullptr;

		explicit FFixture(bool bWithGameInstance = false)
		{
			if (bWithGameInstance)
			{
				Game.Reset(NewObject<UGameInstance>(GEngine));
				Game->InitializeStandalone(FName(*FGuid::NewGuid().ToString()));
				World = Game->GetWorld();
			}
			else
			{
				World = UWorld::CreateWorld(EWorldType::Game, false);
				GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
			}
			auto* Controller = World->SpawnActor<APlayerController>();
			Component = NewObject<UNarrativeSystemComponent>(Controller);
			Controller->AddInstanceComponent(Component);
			Component->RegisterComponent();
			Observer->Component = Component;
			Component->OnLinePresented.AddDynamic(Observer.Get(), &UNarrativeRuntimeObserver::Line);
			Component->OnOptionsPresented.AddDynamic(Observer.Get(), &UNarrativeRuntimeObserver::Options);
			Component->OnDialogueEnded.AddDynamic(Observer.Get(), &UNarrativeRuntimeObserver::Ended);
			for (auto* Asset : { Sequence.Get(), Next.Get() })
			{
				Asset->Initialize();
				Asset->GetMovieScene()->SetTickResolutionDirectly(FFrameRate(24000, 1));
				Asset->GetMovieScene()->SetDisplayRate(FFrameRate(24, 1));
				Asset->GetMovieScene()->SetPlaybackRange(0, 24000);
			}
			GetMutableDefault<UNarrativeRuntimeTestDialogue>()->TestGraph = Graph.Get();
			Graph->EntryNode = Add(nullptr);
			Idle = NewObject<UNarrativeCutsceneNodeInfo>();
			Idle->Cutscene = Sequence.Get();
			FMovieSceneMarkedFrame Intro(FFrameNumber(0));
			Intro.Label = TEXT("Intro");
			Sequence->GetMovieScene()->AddMarkedFrame(Intro);
			FMovieSceneMarkedFrame Start(FFrameNumber(12000));
			Start.Label = TEXT("LoopStart");
			Sequence->GetMovieScene()->AddMarkedFrame(Start);
			FMovieSceneMarkedFrame End(FFrameNumber(24000));
			End.Label = TEXT("LoopEnd");
			Sequence->GetMovieScene()->AddMarkedFrame(End);
			auto* Data = NewObject<UNarrativeSequenceMarks>(Sequence.Get(), NAME_None, RF_Transactional);
			Sequence->AddAssetUserData(Data);
			FNarrativeMarkRule StartRule;
			StartRule.MarkID = TEXT("LoopStart");
			StartRule.bAdvanceDialogueOnReach = true;
			Data->Rules.Add(StartRule);
			FNarrativeMarkRule EndRule;
			EndRule.MarkID = TEXT("LoopEnd");
			EndRule.JumpToMarkID = TEXT("LoopStart");
			Data->Rules.Add(EndRule);
			Cut = Add(Idle);
			Graph->EntryNode->OutputPins[0]->Connection = Cut->InputPin;
			Options = NewObject<UNarrativePlayerOptionsNodeInfo>();
			for (int32 Index = 0; Index < 2; ++Index)
			{
				FOptionLine& Option = Options->Options.AddDefaulted_GetRef();
				Option.OptionGuid = FGuid::NewGuid();
				Option.DialogueLine.DialogueText = FText::AsNumber(Index);
			}
			Choice = Add(Options, 2);
			Cut->OutputPins[0]->Connection = Choice->InputPin;
			Replacement = NewObject<UNarrativeCutsceneNodeInfo>();
			Replacement->Cutscene = Next.Get();
			auto* B = Add(Replacement);
			Choice->OutputPins[0]->Connection = B->InputPin;
			auto* Line = NewObject<UNarrativeDialogueNodeInfo>();
			Line->DialogueLine.DialogueText = FText::FromString(TEXT("after"));
			After = Add(Line);
			B->OutputPins[0]->Connection = After->InputPin;
			Choice->OutputPins[1]->Connection = After->InputPin;
		}

		~FFixture()
		{
			Observer->OnNodeEvent = nullptr;
			Component->StopDialogue();
			FTSTicker::GetCoreTicker().Tick(0.01f);
			GetMutableDefault<UNarrativeRuntimeTestDialogue>()->TestGraph = Previous.Get();
			if (Game.IsValid()) { Game->Shutdown(); }
			World->SetBegunPlay(false);
			World->DestroyWorld(false);
			GEngine->DestroyWorldContext(World);
		}

		UNarrativeRuntimeNode* Add(UNarrativeNodeInfo* Info, int32 Outputs = 1)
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
			for (int32 Index = 0; Index < Outputs; ++Index)
			{
				auto* Pin = NewObject<UNarrativeRuntimePin>(Node);
				Pin->Parent = Node;
				if (auto* InfoOptions = Cast<UNarrativePlayerOptionsNodeInfo>(Info)) { Pin->OptionGuid = InfoOptions->Options[Index].OptionGuid; }
				Node->OutputPins.Add(Pin);
			}
			Graph->Nodes.Add(Node);
			return Node;
		}

		bool Begin() { return Component->BeginDialogue(UNarrativeRuntimeTestDialogue::StaticClass()); }
		ULevelSequencePlayer* Player() const { return Component->GetActiveSequencePlayer(); }
		UNarrativeSequenceMarks* Rules() const
		{
			return CastChecked<UNarrativeSequenceMarks>(Sequence->GetAssetUserDataOfClass(UNarrativeSequenceMarks::StaticClass()));
		}
		void Enter(float Delta = 0.6f)
		{
			TStrongObjectPtr<ULevelSequencePlayer> A(Player());
			if (A)
			{
				A->Update(Delta);
				if (auto Runner = A->GetEvaluationTemplate().GetRunner()) { Runner->Flush(); }
			}
			FTSTicker::GetCoreTicker().Tick(0.01f);
		}
	};

	struct FCameraSetup
	{
		FFixture& F;
		TStrongObjectPtr<UGameInstance> Instance{ NewObject<UGameInstance>(GEngine) };
		TStrongObjectPtr<ULocalPlayer> Local{ NewObject<ULocalPlayer>(GEngine) };
		APlayerController* PC = nullptr;
		ACameraActor* Original = nullptr;
		ACameraActor* CameraA = nullptr;
		ACameraActor* CameraB = nullptr;
		ACameraActor* OverrideCamera = nullptr;
		FGuid Speaker = FGuid::NewGuid();
		FDialogueStartContext Context;

		explicit FCameraSetup(FFixture& InFixture) : F(InFixture)
		{
			F.World->SetGameInstance(Instance.Get());
			F.World->InitializeActorsForPlay(FURL());
			PC = CastChecked<APlayerController>(F.Component->GetOwner());
			PC->Player = Local.Get();
			Local->PlayerController = PC;
			if (PC->PlayerCameraManager) { PC->PlayerCameraManager->Destroy(); }
			PC->PlayerCameraManager = F.World->SpawnActor<APlayerCameraManager>();
			PC->PlayerCameraManager->InitializeFor(PC);
			Original = F.World->SpawnActor<ACameraActor>();
			CameraA = F.World->SpawnActor<ACameraActor>();
			CameraB = F.World->SpawnActor<ACameraActor>();
			OverrideCamera = F.World->SpawnActor<ACameraActor>();
			PC->SetViewTarget(Original);
			F.Component->bEnableDialogueCamera = true;
			Context.CameraActors.Add(ChoiceCameraTag, OverrideCamera);
			Context.SpeakerActors.Add(Speaker, OverrideCamera);
			AddCamera(F.Sequence.Get(), CameraA);
			AddCamera(F.Next.Get(), CameraB);
		}

		~FCameraSetup()
		{
			F.Component->StopDialogue();
			F.World->SetGameInstance(nullptr);
		}

		void AddCamera(ULevelSequence* Sequence, ACameraActor* Camera)
		{
			auto* Scene = Sequence->GetMovieScene();
			const FGuid Binding = Scene->AddPossessable(TEXT("Camera"), ACameraActor::StaticClass());
			Sequence->BindPossessableObject(Binding, *Camera, F.World);
			auto* Track = CastChecked<UMovieSceneCameraCutTrack>(Scene->AddCameraCutTrack(UMovieSceneCameraCutTrack::StaticClass()));
			auto* Section = CastChecked<UMovieSceneCameraCutSection>(Track->CreateNewSection());
			Section->SetRange(TRange<FFrameNumber>(0, 24000));
			Section->SetCameraBindingID(UE::MovieScene::FRelativeObjectBindingID(Binding));
			Section->SetCompletionMode(EMovieSceneCompletionMode::RestoreState);
			Track->AddSection(*Section);
		}

		bool Begin() { return F.Component->BeginDialogueWithContext(UNarrativeRuntimeTestDialogue::StaticClass(), Context); }
	};
}
using namespace SequenceMarkTests;

namespace SequenceMarkTests
{
	bool TestCameraPolicy(FAutomationTestBase& Test, bool bDialogue)
	{
		for (int32 Scenario = 0; Scenario < 7; ++Scenario)
		{
			FFixture F;
			FCameraSetup Cameras(F);
			auto* Line = CastChecked<UNarrativeDialogueNodeInfo>(F.After->NodeInfo);
			if (!bDialogue) { Line->CameraShot.Mode = EDialogueCameraMode::KeepCurrent; }
			if (bDialogue) { F.Cut->OutputPins[0]->Connection = F.After->InputPin; }
			FDialogueCameraShot& Shot = bDialogue ? Line->CameraShot : F.Options->CameraShot;
			Shot.Mode = EDialogueCameraMode::KeepCurrent;
			Shot.CameraTag = ChoiceCameraTag;
			Shot.Target = EDialogueCameraTarget::Speaker;
			Shot.SpeakerGuid = Cameras.Speaker;
			if (Scenario == 1 || Scenario == 6) { Shot.Mode = EDialogueCameraMode::SceneCamera; }
			if (Scenario == 2) { Shot.Mode = EDialogueCameraMode::Actor; }
			if (Scenario >= 3 && Scenario <= 5)
			{
				F.Component->DefaultCameraProfile = NewObject<UDialogueCameraProfile>(F.Component);
				auto& Default = F.Component->DefaultCameraProfile->DefaultShot;
				Default.Mode = Scenario == 3 ? EDialogueCameraMode::KeepCurrent : EDialogueCameraMode::SceneCamera;
				Default.CameraTag = ChoiceCameraTag;
				Shot.Mode = Scenario == 5 ? EDialogueCameraMode::KeepCurrent : EDialogueCameraMode::Default;
			}
			if (Scenario == 6) { F.Component->bEnableDialogueCamera = false; }
			Test.TestTrue(TEXT("Camera policy session starts"), Cameras.Begin());
			TStrongObjectPtr<ULevelSequencePlayer> A(F.Player());
			if (!A) { return false; }
			F.Enter();
			const bool bRelease = Scenario == 1 || Scenario == 2 || Scenario == 4;
			const FString Label = FString::Printf(TEXT("%s case %d"), bDialogue ? TEXT("Dialogue") : TEXT("Options"), Scenario);
			Test.TestEqual(Label + TEXT(" Graph reaches the requested presenter"), F.Component->GetPlaybackState(),
				bDialogue ? ENarrativePlaybackState::WaitingForAdvance : ENarrativePlaybackState::WaitingForOption);
			Test.TestEqual(Label + TEXT(" retained tail follows effective camera mode"), F.Component->IsSequenceIdleLooping(), !bRelease);
			if (bRelease)
			{
				Test.TestNull(Label + TEXT(" player released"), F.Player());
				Test.TestFalse(Label + TEXT(" A no longer plays"), A->IsPlaying());
				if (Scenario == 2)
				{
					AActor* View = Cameras.PC->GetViewTarget();
					Test.TestTrue(Label + TEXT(" actor framing creates a camera"), View && View->IsA<ACameraActor>() && View != Cameras.CameraA);
				}
				else { Test.TestEqual(Label + TEXT(" scene override takes control"), Cameras.PC->GetViewTarget(), static_cast<AActor*>(Cameras.OverrideCamera)); }
				if (!bDialogue)
				{
					F.Component->SelectOption(F.Options->Options[1].OptionGuid);
					Test.TestNull(Label + TEXT(" later KeepCurrent cannot resurrect a released player"), F.Player());
				}
			}
			else
			{
				Test.TestEqual(Label + TEXT(" A survives"), F.Player(), A.Get());
				A->Update(0.2f);
				FTSTicker::GetCoreTicker().Tick(0.01f);
				Test.TestTrue(Label + TEXT(" A still plays"), A->IsPlaying());
				Test.TestEqual(Label + TEXT(" sequence camera survives presenter and director ticks"),
					Cameras.PC->GetViewTarget(), static_cast<AActor*>(Cameras.CameraA));
			}
			F.Component->StopDialogue();
			Test.TestEqual(Label + TEXT(" cancellation restores original view"), Cameras.PC->GetViewTarget(), static_cast<AActor*>(Cameras.Original));
		}
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSequenceSpeakerBindingTest, "IronicRPG.Narrative.Sequence.SpawnableSpeakerBinding",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSequenceSpeakerBindingTest::RunTest(const FString&)
{
	for (const bool bManualOverride : { false, true })
	{
		FFixture F;
		const FName Slot(TEXT("Messenger"));
		const FName LegacyTag(TEXT("Speaker.Messenger"));
		const FGuid SpeakerGuid = FGuid::NewGuid();
		auto* Scene = F.Sequence->GetMovieScene();
		auto* Template = F.World->SpawnActor<APawn>();
		const FGuid Spawnable = MovieSceneHelpers::TryCreateCustomSpawnableBinding(F.Sequence.Get(), Template);
		if (!TestTrue(TEXT("Sequencer creates a native Spawnable"), Spawnable.IsValid())) { return false; }
		auto* SpawnTrack = Scene->AddTrack<UMovieSceneSpawnTrack>(Spawnable);
		if (!TestNotNull(TEXT("Native Spawnable has a spawn track"), SpawnTrack)) { return false; }
		auto* SpawnSection = SpawnTrack->CreateNewSection();
		SpawnSection->SetRange(TRange<FFrameNumber>(12000, 24000));
		SpawnTrack->AddSection(*SpawnSection);
		if (bManualOverride) { UNarrativeSequenceSpeakers::FindOrCreate(*F.Sequence)->Bindings.Add(Slot, Spawnable); }
		else { Scene->TagBinding(LegacyTag, UE::MovieScene::FFixedObjectBindingID(Spawnable, MovieSceneSequenceID::Root)); }
		Scene->TagBinding(TEXT("OrdinaryTag"), UE::MovieScene::FFixedObjectBindingID(Spawnable, MovieSceneSequenceID::Root));
		const auto Slots = F.Idle->GetSpeakerSlotNames();
		TestTrue(TEXT("Only the local Speaker ID is listed for both old and new assets"), Slots.Num() == 1 && Slots[0] == Slot);

		auto* Intro = NewObject<UNarrativeDialogueNodeInfo>();
		Intro->DialogueLine.DialogueText = FText::FromString(TEXT("Before the messenger arrives"));
		auto* IntroNode = F.Add(Intro);
		F.Graph->EntryNode->OutputPins[0]->Connection = IntroNode->InputPin;
		IntroNode->OutputPins[0]->Connection = F.Cut->InputPin;
		F.Idle->SpeakerAssignments.Add(bManualOverride ? Slot : LegacyTag, SpeakerGuid);
		if (bManualOverride) { F.Idle->StartMarkID = TEXT("LoopStart"); }
		if (!TestTrue(TEXT("Dialogue starts"), F.Component->BeginDialogue(UNarrativeRuntimeTestDialogue::StaticClass()))) { return false; }
		auto* Dialogue = F.Component->GetActiveDialogue();
		if (!TestNotNull(TEXT("Dialogue waits before the Sequence"), Dialogue)) { return false; }
		Dialogue->Speakers.AddDefaulted_GetRef().SpeakerGuid = SpeakerGuid;
		TArray<FDialogueSequenceSpeakerBinding> Bindings;
		FString Diagnostic;
		F.Idle->SpeakerAssignments.Reset();
		TestFalse(TEXT("Required slot must be assigned"), F.Idle->ResolveSpeakerBindings(Dialogue, Bindings, Diagnostic));
		F.Idle->SpeakerAssignments.Add(bManualOverride ? Slot : LegacyTag, SpeakerGuid);
		TestTrue(TEXT("A valid assignment resolves the native binding"), F.Idle->ResolveSpeakerBindings(Dialogue, Bindings, Diagnostic));
		if (!bManualOverride)
		{
			TestEqual(TEXT("The first ID edit imports the previous valid tag"), UNarrativeSequenceSpeakers::FindOrCreate(*F.Sequence)->Bindings.FindRef(Slot), Spawnable);
			TestTrue(TEXT("Migration still resolves the previous node assignment"), F.Idle->ResolveSpeakerBindings(Dialogue, Bindings, Diagnostic));
		}

		F.Component->AdvanceDialogue();
		if (!bManualOverride)
		{
			TestNull(TEXT("Speaker is unbound before the Spawn Track begins"), F.Component->GetSpeakerActor(SpeakerGuid));
			F.Enter();
		}
		else
		{
			TestNotNull(TEXT("The initial seek binds its Spawnable before any dialogue handoff"), F.Component->GetSpeakerActor(SpeakerGuid));
			TestFalse(TEXT("An explicit start does not immediately hand off"), F.Component->IsSequencePlayingInBackground());
			F.Enter(0.6f);
		}
		auto* Spawned = F.Component->GetSpeakerActor(SpeakerGuid);
		if (!TestNotNull(TEXT("Evaluation binds the spawned Actor at the handoff Mark"), Spawned)) { return false; }
		TestTrue(TEXT("Speaker remains available after the Graph handoff"), F.Component->IsSequencePlayingInBackground());
		TestTrue(TEXT("Binding refers to the new Actor in this World"), Spawned != Template && Spawned->GetWorld() == F.World);
		auto* AI = F.World->SpawnActor<ARPGAIController>();
		AI->Possess(CastChecked<APawn>(Spawned));
		TestTrue(TEXT("A Sequence speaker acquires story mode when its AI takes control"), AI->IsStoryModeRequested());

		AActor* External = nullptr;
		if (bManualOverride)
		{
			External = F.World->SpawnActor<AActor>();
			TestTrue(TEXT("Blueprint can take over the slot"), F.Component->BindSpeakerActor(F.Component->GetActivePlaybackId(), SpeakerGuid, External));
			TestTrue(TEXT("Replacing a Speaker preserves the Spawnable's independent participation"), AI->IsStoryModeRequested());
		}
		F.Component->SelectOption(F.Options->Options[0].OptionGuid);
		TestEqual(TEXT("Replacing the Sequence clears only its own binding"), F.Component->GetSpeakerActor(SpeakerGuid), External);
		TestFalse(TEXT("A retired Sequence leaves no automatic story request"), AI->IsStoryModeRequested());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSequenceReplaceableSpeakerTest, "IronicRPG.Narrative.Sequence.ReplaceableSpeakers",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSequenceReplaceableSpeakerTest::RunTest(const FString&)
{
	using namespace NarrativeSequenceTestBindings;
	for (const bool bMissingSpeaker : { false, true })
	{
		FFixture F;
		auto* Controller = CastChecked<APlayerController>(F.Component->GetOwner());
		auto* Pawn = F.World->SpawnActor<ACharacter>();
		auto* PreviewHero = F.World->SpawnActor<ACharacter>(FVector(1000.0, 0.0, 0.0), FRotator::ZeroRotator);
		auto* Guide = F.World->SpawnActor<AActor>();
		Controller->Possess(Pawn);
		const FName HeroId(TEXT("Hero"));
		const FName GuideId(TEXT("Guide"));
		const FGuid HeroSpeaker = FGuid::NewGuid();
		const FGuid GuideSpeaker = FGuid::NewGuid();
		const FGuid HeroBinding = AddReplaceable(*F.Sequence, *PreviewHero, HeroId);
		const FGuid GuideBinding = AddReplaceable(*F.Sequence, *Guide, GuideId);
		if (!TestTrue(TEXT("Native Replaceable bindings are created"), HeroBinding.IsValid() && GuideBinding.IsValid())) { return false; }
		auto* Track = F.Sequence->GetMovieScene()->AddTrack<UMovieScene3DTransformTrack>(HeroBinding);
		auto* Section = CastChecked<UMovieScene3DTransformSection>(Track->CreateNewSection());
		Section->SetRange(TRange<FFrameNumber>::All());
		Section->GetChannelProxy().GetChannel<FMovieSceneDoubleChannel>(0)->SetDefault(350.0);
		Track->AddSection(*Section);
		F.Idle->StartMarkID = TEXT("LoopStart");
		F.Idle->SpeakerAssignments.Add(HeroId, HeroSpeaker);
		F.Idle->SpeakerAssignments.Add(GuideId, GuideSpeaker);
		auto* Intro = NewObject<UNarrativeDialogueNodeInfo>();
		Intro->DialogueLine.DialogueText = FText::FromString(TEXT("Before binding"));
		auto* IntroNode = F.Add(Intro);
		F.Graph->EntryNode->OutputPins[0]->Connection = IntroNode->InputPin;
		IntroNode->OutputPins[0]->Connection = F.Cut->InputPin;
		auto* Trigger = F.World->SpawnActor<ADialogueTrigger>();
		auto& PlayerBinding = Trigger->SpeakerBindings.AddDefaulted_GetRef();
		PlayerBinding.SpeakerGuid = HeroSpeaker;
		PlayerBinding.Source = EDialogueSpeakerBindingSource::PlayerPawn;
		const auto Context = Trigger->BuildStartContext(Controller, {});
		TestEqual(TEXT("The Trigger captures the requesting Controller's Pawn"), Trigger->GetBoundSpeakerActor(HeroSpeaker, Controller), static_cast<AActor*>(Pawn));
		if (!TestTrue(TEXT("Dialogue starts before resolving the Sequence"),
			F.Component->BeginDialogueWithContext(UNarrativeRuntimeTestDialogue::StaticClass(), Context))) { return false; }
		auto* Dialogue = F.Component->GetActiveDialogue();
		Dialogue->Speakers.AddDefaulted_GetRef().SpeakerGuid = HeroSpeaker;
		Dialogue->Speakers.AddDefaulted_GetRef().SpeakerGuid = GuideSpeaker;
		const FGuid Playback = F.Component->GetActivePlaybackId();
		if (!bMissingSpeaker) { F.Component->BindSpeakerActor(Playback, GuideSpeaker, Guide); }
		F.Component->AdvanceDialogue();

		if (bMissingSpeaker)
		{
			TestNull(TEXT("A missing Actor prevents the Sequence starting"), F.Player());
			TestEqual(TEXT("Failure is reported"), F.Observer->LastReason, ENarrativeEndReason::Failed);
			TestTrue(TEXT("Failure identifies the unresolved slot"), F.Component->LastDiagnostic.Contains(TEXT("'Guide'")));
			TestTrue(TEXT("No transform ran for the other valid slot"), FMath::IsNearlyZero(Pawn->GetActorLocation().X));
			continue;
		}
		if (!TestNotNull(TEXT("The first seek starts with both overrides"), F.Player())) { return false; }
		auto Objects = [&](FGuid Binding)
		{
			return F.Player()->GetBoundObjects(UE::MovieScene::FFixedObjectBindingID(Binding, MovieSceneSequenceID::Root));
		};
		TestTrue(TEXT("The Hero track binds the exact controlled Pawn"), Objects(HeroBinding) == TArray<UObject*>{ Pawn });
		TestTrue(TEXT("The Guide track binds the exact Dialogue Actor"), Objects(GuideBinding) == TArray<UObject*>{ Guide });
		TestTrue(TEXT("The first seek applies the transform to the controlled Pawn"), FMath::IsNearlyEqual(Pawn->GetActorLocation().X, 350.0));
		TestEqual(TEXT("Dialogue sees the same Hero Actor during the idle handoff"), F.Component->GetSpeakerActor(HeroSpeaker), static_cast<AActor*>(Pawn));
		TestFalse(TEXT("Initial replaceable binding does not advance the dialogue"), F.Component->IsSequencePlayingInBackground());
		F.Enter(0.6f);
		F.Component->SelectOption(F.Options->Options[0].OptionGuid);
		TestEqual(TEXT("Replacing the Sequence preserves the Trigger's Hero binding"), F.Component->GetSpeakerActor(HeroSpeaker), static_cast<AActor*>(Pawn));
		TestTrue(TEXT("The two external Actors survive Sequence retirement"), IsValid(Pawn) && IsValid(Guide));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSequenceCompletionOwnershipTest, "IronicRPG.Narrative.Sequence.CompletionStateAndSpawnOwnership",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSequenceCompletionOwnershipTest::RunTest(const FString&)
{
	using namespace NarrativeSequenceTestBindings;
	for (const bool bKeep : { false, true })
	{
		FFixture F;
		F.Rules()->Rules.Reset();
		auto* Controller = CastChecked<APlayerController>(F.Component->GetOwner());
		auto* Pawn = F.World->SpawnActor<ACharacter>();
		auto* Preview = F.World->SpawnActor<ACharacter>(FVector(1000.0, 0.0, 0.0), FRotator::ZeroRotator);
		Controller->Possess(Pawn);
		const FName HeroId(TEXT("Hero"));
		const FGuid HeroSpeaker = FGuid::NewGuid();
		const FGuid HeroBinding = AddReplaceable(*F.Sequence, *Preview, HeroId);
		const FGuid SpawnBinding = MovieSceneHelpers::TryCreateCustomSpawnableBinding(F.Sequence.Get(), Preview);
		auto* Scene = F.Sequence->GetMovieScene();
		auto* Spawnable = Cast<UMovieSceneSpawnableBindingBase>(
			static_cast<UMovieSceneSequence*>(F.Sequence.Get())->GetBindingReferences()->GetCustomBinding(SpawnBinding, 0));
		if (!TestTrue(TEXT("Replaceable and native Spawnable are configured"), HeroBinding.IsValid() && Spawnable != nullptr)) { return false; }
		Spawnable->SpawnOwnership = bKeep ? ESpawnOwnership::External : ESpawnOwnership::InnerSequence;
		auto* SpawnTrack = Scene->AddTrack<UMovieSceneSpawnTrack>(SpawnBinding);
		auto* SpawnSection = SpawnTrack->CreateNewSection();
		SpawnSection->SetRange(Scene->GetPlaybackRange());
		SpawnTrack->AddSection(*SpawnSection);

		for (const auto& [Binding, X] : { TPair<FGuid, double>(HeroBinding, 350.0), { SpawnBinding, 600.0 } })
		{
			auto* Track = Scene->AddTrack<UMovieScene3DTransformTrack>(Binding);
			auto* Section = CastChecked<UMovieScene3DTransformSection>(Track->CreateNewSection());
			Section->SetRange(Scene->GetPlaybackRange());
			Section->SetCompletionMode(bKeep ? EMovieSceneCompletionMode::KeepState : EMovieSceneCompletionMode::RestoreState);
			Section->GetChannelProxy().GetChannel<FMovieSceneDoubleChannel>(0)->SetDefault(X);
			Section->GetChannelProxy().GetChannel<FMovieSceneDoubleChannel>(5)->SetDefault(70.0);
			Track->AddSection(*Section);
		}
		F.Idle->SpeakerAssignments.Add(HeroId, HeroSpeaker);
		auto* Intro = NewObject<UNarrativeDialogueNodeInfo>();
		Intro->DialogueLine.DialogueText = FText::FromString(TEXT("Before the Sequence"));
		auto* IntroNode = F.Add(Intro);
		F.Graph->EntryNode->OutputPins[0]->Connection = IntroNode->InputPin;
		IntroNode->OutputPins[0]->Connection = F.Cut->InputPin;
		if (!TestTrue(TEXT("Dialogue starts"), F.Begin())) { return false; }
		F.Component->GetActiveDialogue()->Speakers.AddDefaulted_GetRef().SpeakerGuid = HeroSpeaker;
		F.Component->BindSpeakerActor(F.Component->GetActivePlaybackId(), HeroSpeaker, Pawn);
		F.Component->AdvanceDialogue();
		F.Enter();
		if (!TestNotNull(TEXT("Sequence is active before reaching its end"), F.Player())) { return false; }
		const auto Objects = F.Player()->GetBoundObjects(UE::MovieScene::FFixedObjectBindingID(SpawnBinding, MovieSceneSequenceID::Root));
		if (!TestEqual(TEXT("The native Spawnable appears during playback"), Objects.Num(), 1)) { return false; }
		TWeakObjectPtr<AActor> Spawned(CastChecked<AActor>(Objects[0]));
		TestTrue(TEXT("Replaceable is at the authored pose during playback"),
			FMath::IsNearlyEqual(Pawn->GetActorLocation().X, 350.0) && FMath::IsNearlyEqual(Pawn->GetActorRotation().Yaw, 70.0));
		F.Enter();
		TestNull(TEXT("Natural completion releases the Narrative Sequence player"), F.Player());
		TestEqual(TEXT("Narrative continues to the next node"), F.Observer->OptionsCount, 1);
		TestTrue(TEXT("The Replaceable retains or restores its transform according to the Section"),
			FMath::IsNearlyEqual(Pawn->GetActorLocation().X, bKeep ? 350.0 : 0.0) &&
			FMath::IsNearlyEqual(Pawn->GetActorRotation().Yaw, bKeep ? 70.0 : 0.0));
		TestEqual(TEXT("Only External ownership keeps the spawned Actor alive"), Spawned.IsValid(), bKeep);
		if (bKeep && Spawned.IsValid())
		{
			TestTrue(TEXT("The retained Spawnable also keeps its authored pose"),
				FMath::IsNearlyEqual(Spawned->GetActorLocation().X, 600.0) && FMath::IsNearlyEqual(Spawned->GetActorRotation().Yaw, 70.0));
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSequenceExitCameraTest, "IronicRPG.Narrative.Sequence.ExitCameraHandoff",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSequenceExitCameraTest::RunTest(const FString&)
{
	for (const auto Mode : { EDialogueSequenceExitCamera::SequenceDefault, EDialogueSequenceExitCamera::Gameplay,
		EDialogueSequenceExitCamera::PreviousView, EDialogueSequenceExitCamera::DialogueShot })
	{
		FFixture F;
		FCameraSetup Cameras(F);
		F.Rules()->Rules.Reset();
		F.Options->CameraShot.Mode = EDialogueCameraMode::KeepCurrent;
		auto* Pawn = F.World->SpawnActor<ACharacter>();
		Cameras.PC->Possess(Pawn);
		Pawn->bUseControllerRotationYaw = false;
		Pawn->SetActorRotation(FRotator(0.0, 75.0, 0.0));
		const FRotator PreviousControlRotation(-15.0, 145.0, 0.0);
		Cameras.PC->SetControlRotation(PreviousControlRotation);
		auto* Arm = NewObject<URPGSpringArmComponent>(Pawn);
		Arm->SetupAttachment(Pawn->GetRootComponent());
		Arm->bUsePawnControlRotation = true;
		Arm->bDoCollisionTest = false;
		Arm->RegisterComponent();
		Arm->TargetArmLength = 510.0f;
		Cameras.Original->SetActorLocation(FVector(100.0, 0.0, 0.0));
		Cameras.OverrideCamera->SetActorLocation(FVector(200.0, 0.0, 0.0));
		Cameras.CameraA->SetActorLocation(FVector(1000.0, 0.0, 0.0));
		Cameras.PC->SetViewTarget(Cameras.Original);
		F.Idle->ExitCameraTarget = Mode;
		const bool bHasSequenceBlend = Mode != EDialogueSequenceExitCamera::PreviousView;
		if (bHasSequenceBlend)
		{
			auto* Blend = NewObject<UNarrativeSequenceCameraBlend>(F.Sequence.Get());
			Blend->Duration = 0.5f;
			Blend->BlendCurve = VTBlend_EaseIn;
			Blend->BlendExponent = 2.0f;
			F.Sequence->AddAssetUserData(Blend);
		}
		F.Idle->ExitCameraShot.Mode = EDialogueCameraMode::SceneCamera;
		F.Idle->ExitCameraShot.CameraTag = ChoiceCameraTag;
		F.Idle->ExitCameraShot.bUseBlend = true;
		F.Idle->ExitCameraShot.bOverrideBlendTime = true;
		F.Idle->ExitCameraShot.BlendTime = 1.75f;
		if (!TestTrue(TEXT("Dialogue starts with the Camera Cut"), Cameras.Begin())) { return false; }
		F.Enter();
		TestEqual(TEXT("The Sequence has camera ownership before finishing"), Cameras.PC->GetViewTarget(), static_cast<AActor*>(Cameras.CameraA));
		F.Enter();
		TestNull(TEXT("The handoff does not keep the Sequence alive"), F.Player());
		TestEqual(TEXT("The graph continues while the camera blends"), F.Observer->OptionsCount, 1);
		AActor* Expected = Cameras.Original;
		if (Mode == EDialogueSequenceExitCamera::Gameplay) { Expected = Pawn; }
		if (Mode == EDialogueSequenceExitCamera::DialogueShot) { Expected = Cameras.OverrideCamera; }
		TestEqual(TEXT("The selected target receives the view"), Cameras.PC->GetViewTarget(), Expected);
		const bool bGameplay = Mode == EDialogueSequenceExitCamera::Gameplay;
		TestTrue(TEXT("Only gameplay restores the default facing direction"), Cameras.PC->GetControlRotation().Equals(
			bGameplay ? FRotator(0.0, 75.0, 0.0) : PreviousControlRotation));
		TestEqual(TEXT("Only gameplay restores the spring arm's authored zoom"), Arm->TargetArmLength,
			bGameplay ? GetDefault<URPGSpringArmComponent>()->TargetArmLength : 510.0f);
		auto* Manager = Cameras.PC->PlayerCameraManager.Get();
		Manager->UpdateCamera(0.125f);
		const double TargetX = Expected->GetActorLocation().X;
		if (Mode != EDialogueSequenceExitCamera::SequenceDefault && bHasSequenceBlend)
		{
			const double ExpectedX = FMath::Lerp(1000.0, TargetX, 0.0625);
			TestTrue(TEXT("The LS duration, curve and exponent drive the blend"), FMath::IsNearlyEqual(Manager->GetCameraLocation().X, ExpectedX, 0.01));
			Manager->UpdateCamera(0.375f);
		}
		TestTrue(TEXT("The view reaches its target at the LS duration, or cuts when no blend applies"),
			FMath::IsNearlyEqual(Manager->GetCameraLocation().X, TargetX));
	}

	FFixture F;
	FCameraSetup Cameras(F);
	F.Rules()->Rules.Reset();
	Cameras.PC->Possess(F.World->SpawnActor<ACharacter>());
	Cameras.PC->SetViewTarget(Cameras.Original);
	F.Idle->ExitCameraTarget = EDialogueSequenceExitCamera::Gameplay;
	TestTrue(TEXT("An interruptible Sequence starts"), Cameras.Begin());
	F.Enter();
	F.Component->StopDialogue();
	TestEqual(TEXT("Cancellation uses normal camera cleanup"), Cameras.PC->GetViewTarget(), static_cast<AActor*>(Cameras.Original));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSequenceNativeExitCameraResetTest, "IronicRPG.Narrative.Sequence.NativeExitBlendUsesResetGameplayCamera",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSequenceNativeExitCameraResetTest::RunTest(const FString&)
{
	for (const bool bAlsoHasDialogueBlend : { false, true })
	{
		FFixture F;
		FCameraSetup Cameras(F);
		F.Rules()->Rules.Reset();
		F.Options->CameraShot.Mode = EDialogueCameraMode::KeepCurrent;
		F.Idle->ExitCameraTarget = EDialogueSequenceExitCamera::Gameplay;
		if (bAlsoHasDialogueBlend)
		{
			auto* Blend = NewObject<UNarrativeSequenceCameraBlend>(F.Sequence.Get());
			Blend->Duration = 0.5f;
			F.Sequence->AddAssetUserData(Blend);
		}
		auto* Pawn = F.World->SpawnActor<ACharacter>();
		Pawn->bUseControllerRotationYaw = false;
		Pawn->SetActorRotation(FRotator(0.0, 75.0, 0.0));
		Cameras.PC->Possess(Pawn);
		auto* Arm = NewObject<URPGSpringArmComponent>(Pawn);
		Pawn->AddInstanceComponent(Arm);
		Arm->SetupAttachment(Pawn->GetRootComponent());
		Arm->bUsePawnControlRotation = true;
		Arm->bDoCollisionTest = false;
		Arm->RegisterComponent();
		auto* Camera = NewObject<UCameraComponent>(Pawn);
		Pawn->AddInstanceComponent(Camera);
		Camera->SetupAttachment(Arm, USpringArmComponent::SocketName);
		Camera->RegisterComponent();
		Arm->ResetGameplayCamera(*Cameras.PC);
		FMinimalViewInfo Desired;
		Pawn->CalcCamera(0.0f, Desired);
		Cameras.PC->SetControlRotation(FRotator(-25.0, 170.0, 0.0));
		Arm->TargetArmLength = 550.0f;
		Arm->TickComponent(0.0f, LEVELTICK_All, nullptr);
		Cameras.PC->SetViewTarget(Pawn);
		Cameras.CameraA->SetActorLocation(FVector(1000.0, 0.0, 300.0));
		auto* Track = CastChecked<UMovieSceneCameraCutTrack>(F.Sequence->GetMovieScene()->GetCameraCutTrack());
		Track->bCanBlend = true;
		auto* Section = CastChecked<UMovieSceneCameraCutSection>(Track->GetAllSections()[0]);
		Section->Easing.bManualEaseOut = true;
		Section->Easing.ManualEaseOutDuration = 12000;
		if (!TestTrue(TEXT("Gameplay handoff starts with a native camera cut"), Cameras.Begin())) { return false; }
		F.Enter(0.25f);
		TestTrue(TEXT("Playback leaves the initial gameplay angle alone before native ease-out"),
			Cameras.PC->GetControlRotation().Equals(FRotator(-25.0, 170.0, 0.0)));
		F.Enter(0.5f);
		TestEqual(TEXT("Native ease-out blends towards the live player pawn"),
			Cameras.PC->PlayerCameraManager->PendingViewTarget.Target.Get(), static_cast<AActor*>(Pawn));
		TestTrue(TEXT("The native transition is still in progress"), Cameras.PC->PlayerCameraManager->BlendTimeToGo > 0.0f);
		Cameras.PC->PlayerCameraManager->UpdateCamera(0.25f);
		TestTrue(TEXT("The native tail blend already targets the default gameplay direction"),
			Cameras.PC->GetControlRotation().Equals(FRotator(0.0, 75.0, 0.0)));
		TestEqual(TEXT("The native tail blend already targets the default gameplay distance"),
			Arm->TargetArmLength, GetDefault<URPGSpringArmComponent>()->TargetArmLength);
		F.Enter(0.2f);
		Cameras.PC->PlayerCameraManager->UpdateCamera(0.5f);
		const FMinimalViewInfo BeforeEnd = Cameras.PC->PlayerCameraManager->GetCameraCacheView();
		TestTrue(TEXT("The native blend reaches the reset gameplay camera before the sequence finishes"),
			BeforeEnd.Location.Equals(Desired.Location, 0.1) && BeforeEnd.Rotation.Equals(Desired.Rotation, 0.1));
		F.Enter(0.1f);
		Cameras.PC->PlayerCameraManager->UpdateCamera(0.0f);
		TestNull(TEXT("Sequence finishes after its native tail blend"), F.Player());
		const FMinimalViewInfo AfterEnd = Cameras.PC->PlayerCameraManager->GetCameraCacheView();
		TestTrue(TEXT("Sequence completion does not snap the gameplay camera"),
			AfterEnd.Location.Equals(BeforeEnd.Location, 0.1) && AfterEnd.Rotation.Equals(BeforeEnd.Rotation, 0.1));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSequenceIdleDialogueCameraPolicyTest, "IronicRPG.Narrative.Sequence.Marks.DialogueCameraPolicy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSequenceIdleDialogueCameraPolicyTest::RunTest(const FString&)
{
	return TestCameraPolicy(*this, true);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSequenceIdleOptionsCameraPolicyTest, "IronicRPG.Narrative.Sequence.Marks.OptionsCameraPolicy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSequenceIdleOptionsCameraPolicyTest::RunTest(const FString&)
{
	return TestCameraPolicy(*this, false);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkStartAndLoopTest, "IronicRPG.Narrative.Sequence.Marks.StartEncounterJumpAndLoop",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkStartAndLoopTest::RunTest(const FString&)
{
	FFixture F;
	TestTrue(TEXT("No Start Mark starts at Playback Start"), F.Begin());
	TStrongObjectPtr<ULevelSequencePlayer> A(F.Player());
	if (!TestNotNull(TEXT("Player"), A.Get())) { return false; }
	TestEqual(TEXT("Starts at root start"), A->GetCurrentTime().AsSeconds(), 0.0);
	F.Enter();
	TestEqual(TEXT("Encountering notification mark opens choices"), F.Observer->OptionsCount, 1);
	TestEqual(TEXT("At LoopStart"), F.Component->GetActiveSequenceMark(), FName(TEXT("LoopStart")));
	for (int32 Index = 0; Index < 15; ++Index) { F.Enter(); }
	TestEqual(TEXT("Loop End immediately jumps back to Loop Start"), A->GetCurrentTime().Time.FrameNumber.Value, 12000);
	TestEqual(TEXT("Same player survives every jump"), F.Player(), A.Get());
	TestEqual(TEXT("Notifications only hand off once"), F.Observer->OptionsCount, 1);
	TestTrue(TEXT("Time-advancing loop query"), F.Component->IsSequenceIdleLooping());
	TestTrue(TEXT("Choose next Sequence"), F.Component->SelectOption(F.Options->Options[0].OptionGuid));
	TestTrue(TEXT("Replacement uses another player"), F.Player() && F.Player() != A.Get());
	F.Enter(1.2f);
	TestEqual(TEXT("Normal replacement end follows Graph"), F.Component->GetPlaybackState(), ENarrativePlaybackState::WaitingForAdvance);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSequenceParticipantContinuityTest, "IronicRPG.Narrative.Sequence.ParticipantsAcrossChoices",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSequenceParticipantContinuityTest::RunTest(const FString&)
{
	FFixture F;
	auto* Pawn = F.World->SpawnActor<APawn>();
	auto* AI = F.World->SpawnActor<ARPGAIController>();
	AI->Possess(Pawn);
	const TSharedRef<int32> Exits = MakeShared<int32>(0);
	F.Observer->OnStoryModeChanged = [Exits](bool bRequested) { if (!bRequested) { ++*Exits; } };
	AI->OnStoryModeRequestedChanged.AddDynamic(F.Observer.Get(), &UNarrativeRuntimeObserver::StoryModeChanged);
	FDialogueStartContext Context;
	Context.AdditionalParticipants.Add(Pawn);
	TestTrue(TEXT("Sequence dialogue accepts silent participants"),
		F.Component->BeginDialogueWithContext(UNarrativeRuntimeTestDialogue::StaticClass(), Context));
	TestTrue(TEXT("First Sequence has story control"), AI->IsStoryModeRequested());
	TStrongObjectPtr<ULevelSequencePlayer> First(F.Player());
	if (!TestNotNull(TEXT("First player exists"), First.Get())) { return false; }
	F.Enter();
	TestEqual(TEXT("The Graph hands off to choices"), F.Component->GetPlaybackState(), ENarrativePlaybackState::WaitingForOption);
	TestTrue(TEXT("Idle loop and choices retain participants"), AI->IsStoryModeRequested() && F.Component->IsSequenceIdleLooping());
	F.Component->SelectOption(F.Options->Options[0].OptionGuid);
	TestTrue(TEXT("The next Sequence replaces the player"), F.Player() && F.Player() != First.Get());
	TestTrue(TEXT("Sequence retirement does not release dialogue participants"), AI->IsStoryModeRequested() && *Exits == 0);
	F.Enter(1.2f);
	TestEqual(TEXT("The next Sequence finishes into a line"), F.Component->GetPlaybackState(), ENarrativePlaybackState::WaitingForAdvance);
	TestTrue(TEXT("Participation survives natural Sequence completion"), AI->IsStoryModeRequested() && *Exits == 0);
	F.Component->AdvanceDialogue();
	TestFalse(TEXT("Dialogue completion releases participants"), AI->IsStoryModeRequested());
	TestEqual(TEXT("Only one final release notification is emitted"), *Exits, 1);
	F.Observer->OnStoryModeChanged = nullptr;
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSequenceSpawnedParticipantTest, "IronicRPG.Narrative.Sequence.SpawnedParticipants",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSequenceSpawnedParticipantTest::RunTest(const FString&)
{
	for (int32 Scenario = 0; Scenario < 4; ++Scenario)
	{
		const bool bKeep = (Scenario & 1) != 0;
		const bool bNested = (Scenario & 2) != 0;
		FFixture F;
		TStrongObjectPtr<ULevelSequence> Nested(NewObject<ULevelSequence>());
		Nested->Initialize();
		Nested->GetMovieScene()->SetTickResolutionDirectly(FFrameRate(24000, 1));
		Nested->GetMovieScene()->SetPlaybackRange(0, 24000);
		ULevelSequence* Sequence = bNested ? Nested.Get() : F.Sequence.Get();
		if (bNested)
		{
			auto* SubTrack = F.Sequence->GetMovieScene()->AddTrack<UMovieSceneSubTrack>();
			auto* SubSection = CastChecked<UMovieSceneSubSection>(SubTrack->CreateNewSection());
			SubSection->SetSequence(Nested.Get());
			SubSection->SetRange(TRange<FFrameNumber>(0, 24000));
			SubTrack->AddSection(*SubSection);
		}
		auto* Bystander = F.World->SpawnActor<APawn>();
		auto* BystanderAI = F.World->SpawnActor<ARPGAIController>();
		BystanderAI->Possess(Bystander);
		auto* Preview = F.World->SpawnActor<APawn>();
		const FName RetainedTag(TEXT("RetainedLSParticipant"));
		Preview->Tags.Add(RetainedTag);
		auto* Gameplay = NewObject<UNarrativeInteractionModeNodeInfo>();
		Gameplay->InteractionMode = EDialogueInteractionMode::FreeMovement;
		auto& Keep = Gameplay->KeepStoryModeParticipants.AddDefaulted_GetRef();
		Keep.Source = EDialogueStoryModeParticipantSource::ParticipantTag;
		Keep.ParticipantTag = RetainedTag;
		auto* GameplayNode = F.Add(Gameplay);
		F.Choice->OutputPins[0]->Connection->Parent->OutputPins[0]->Connection = GameplayNode->InputPin;
		GameplayNode->OutputPins[0]->Connection = F.After->InputPin;
		const FGuid Binding = MovieSceneHelpers::TryCreateCustomSpawnableBinding(Sequence, Preview);
		auto* Spawnable = Cast<UMovieSceneSpawnableBindingBase>(
			static_cast<UMovieSceneSequence*>(Sequence)->GetBindingReferences()->GetCustomBinding(Binding, 0));
		if (!TestNotNull(TEXT("Native pawn Spawnable is created without a Speaker ID"), Spawnable)) { return false; }
		Spawnable->SpawnOwnership = bKeep ? ESpawnOwnership::External : ESpawnOwnership::InnerSequence;
		auto* Track = Sequence->GetMovieScene()->AddTrack<UMovieSceneSpawnTrack>(Binding);
		auto* Section = Track->CreateNewSection();
		Section->SetRange(TRange<FFrameNumber>(6000, 24000));
		Track->AddSection(*Section);
		Preview->Destroy();
		if (!TestTrue(TEXT("Dialogue starts before the pawn exists"), F.Begin())) { return false; }
		FMovieSceneSequenceID SequenceID = MovieSceneSequenceID::Root;
		if (bNested)
		{
			const auto* Hierarchy = F.Player()->GetEvaluationTemplate().GetHierarchy();
			if (!TestNotNull(TEXT("Nested Sequence is compiled into the hierarchy"), Hierarchy)) { return false; }
			for (const auto& Pair : Hierarchy->AllSubSequenceData())
			{
				if (Pair.Value.GetSequence() == Nested.Get()) { SequenceID = Pair.Key; break; }
			}
			if (!TestTrue(TEXT("The actual nested instance is addressed"), SequenceID != MovieSceneSequenceID::Root)) { return false; }
		}
		const UE::MovieScene::FFixedObjectBindingID ObjectBinding(Binding, SequenceID);
		TestTrue(TEXT("Spawn section has not started"), F.Player()->GetBoundObjects(ObjectBinding).IsEmpty());
		F.Enter(0.3f);
		const auto Objects = F.Player()->GetBoundObjects(ObjectBinding);
		if (!TestEqual(TEXT("Pawn appears midway through the native Sequence"), Objects.Num(), 1)) { return false; }
		TWeakObjectPtr<APawn> Spawned(CastChecked<APawn>(Objects[0]));
		auto* AI = F.World->SpawnActor<ARPGAIController>();
		AI->Possess(Spawned.Get());
		TestTrue(TEXT("A silent LS Spawnable automatically requests StoryMode after AI possession"), AI->IsStoryModeRequested());
		TestFalse(TEXT("Existing scene pawns are not automatically enrolled"), BystanderAI->IsStoryModeRequested());
		F.Component->SetInteractionMode(EDialogueInteractionMode::FreeMovement);
		TestTrue(TEXT("A rejected gameplay switch during foreground LS preserves story control"), AI->IsStoryModeRequested());
		F.Enter(0.3f);
		TestTrue(TEXT("Options retain the spawned participant"), AI->IsStoryModeRequested());
		F.Component->SelectOption(F.Options->Options[0].OptionGuid);
		TestEqual(TEXT("Native spawn ownership still controls actor lifetime"), Spawned.IsValid(), bKeep);
		TestEqual(TEXT("Only retained participants keep StoryMode across LS retirement"), AI->IsStoryModeRequested(), bKeep);
		F.Enter(1.2f);
		TestEqual(TEXT("Retained pawn stays in StoryMode after the next LS"), AI->IsStoryModeRequested(), bKeep);
		F.Component->SetInteractionMode(EDialogueInteractionMode::FreeMovement);
		TestTrue(TEXT("Dialogue continues after releasing LS-spawned participants to gameplay"), F.Component->IsDialogueActive());
		TestFalse(TEXT("A retained LS pawn becomes autonomous before dialogue ends"), AI->IsStoryModeRequested());
		F.Component->SetInteractionMode(EDialogueInteractionMode::Focused);
		TestEqual(TEXT("Returning to Focused reacquires only retained LS pawns"), AI->IsStoryModeRequested(), bKeep);
		F.Component->AdvanceDialogue();
		TestFalse(TEXT("Dialogue completion releases the spawned participant"), AI->IsStoryModeRequested());
		if (Spawned.IsValid()) { Spawned->Destroy(); }
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSequenceRetainedSpeakerPolicyTest, "IronicRPG.Narrative.Sequence.RetainedSpeakerStoryMode",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSequenceRetainedSpeakerPolicyTest::RunTest(const FString&)
{
	FFixture F;
	const FGuid SpeakerId = FGuid::NewGuid();
	auto* Preview = F.World->SpawnActor<APawn>();
	const FGuid Binding = MovieSceneHelpers::TryCreateCustomSpawnableBinding(F.Sequence.Get(), Preview);
	auto* Spawnable = CastChecked<UMovieSceneSpawnableBindingBase>(
		static_cast<UMovieSceneSequence*>(F.Sequence.Get())->GetBindingReferences()->GetCustomBinding(Binding, 0));
	Spawnable->SpawnOwnership = ESpawnOwnership::External;
	auto* Track = F.Sequence->GetMovieScene()->AddTrack<UMovieSceneSpawnTrack>(Binding);
	auto* Section = Track->CreateNewSection();
	Section->SetRange(F.Sequence->GetMovieScene()->GetPlaybackRange());
	Track->AddSection(*Section);
	UNarrativeSequenceSpeakers::FindOrCreate(*F.Sequence)->Bindings.Add(TEXT("Guide"), Binding);
	F.Idle->SpeakerAssignments.Add(TEXT("Guide"), SpeakerId);
	auto* Intro = NewObject<UNarrativeDialogueNodeInfo>();
	Intro->DialogueLine.DialogueText = FText::FromString(TEXT("Before the LS"));
	auto* IntroNode = F.Add(Intro);
	F.Graph->EntryNode->OutputPins[0]->Connection = IntroNode->InputPin;
	IntroNode->OutputPins[0]->Connection = F.Cut->InputPin;
	auto* Gameplay = NewObject<UNarrativeInteractionModeNodeInfo>();
	Gameplay->InteractionMode = EDialogueInteractionMode::FreeMovement;
	Gameplay->KeepStoryModeParticipants.AddDefaulted_GetRef().SpeakerGuid = SpeakerId;
	auto* GameplayNode = F.Add(Gameplay);
	F.Choice->OutputPins[0]->Connection->Parent->OutputPins[0]->Connection = GameplayNode->InputPin;
	GameplayNode->OutputPins[0]->Connection = F.After->InputPin;
	if (!TestTrue(TEXT("Dialogue starts before the LS role is created"), F.Begin())) { return false; }
	F.Component->GetActiveDialogue()->Speakers.AddDefaulted_GetRef().SpeakerGuid = SpeakerId;
	F.Component->AdvanceDialogue();
	auto* Pawn = Cast<APawn>(F.Component->GetSpeakerActor(SpeakerId));
	if (!TestNotNull(TEXT("LS creates the Speaker Pawn"), Pawn)) { return false; }
	auto* AI = F.World->SpawnActor<ARPGAIController>();
	AI->Possess(Pawn);
	F.Enter();
	F.Component->SelectOption(F.Options->Options[0].OptionGuid);
	TestNull(TEXT("Retiring the first LS releases its live Speaker binding"), F.Component->GetSpeakerActor(SpeakerId));
	F.Enter(1.2f);
	TestEqual(TEXT("The later mode node selects gameplay"), F.Component->GetInteractionMode(), EDialogueInteractionMode::FreeMovement);
	TestTrue(TEXT("Speaker selection retains the native LS actor after its binding retires"), AI->IsStoryModeRequested());
	F.Component->BindSpeakerActor(F.Component->GetActivePlaybackId(), SpeakerId, nullptr);
	TestFalse(TEXT("Explicit unbinding also clears the remembered sequence role"), AI->IsStoryModeRequested());
	F.Component->StopDialogue();
	TestTrue(TEXT("Story ownership never changes External Actor lifetime"), IsValid(Pawn));
	Pawn->Destroy();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSequenceEnemyGroupTest, "IronicRPG.Narrative.Sequence.EnemyGroupReservations",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSequenceEnemyGroupTest::RunTest(const FString&)
{
	for (int32 Scenario = 0; Scenario < 4; ++Scenario)
	{
		const bool bSpawn = Scenario == 1;
		const bool bForeignWorld = Scenario == 2;
		const bool bPreviouslyCleared = Scenario == 3;
		FFixture F(bPreviouslyCleared);
		UWorld* GroupWorld = bForeignWorld ? UWorld::CreateWorld(EWorldType::Game, false) : F.World;
		if (bForeignWorld) { GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(GroupWorld); }
		auto* Group = GroupWorld->SpawnActor<AEnemyGroup>();
		Group->bAllowFutureEnemies = true;
		if (bPreviouslyCleared)
		{
			auto* Settings = CastChecked<ARPGWorldSettings>(GroupWorld->GetWorldSettings());
			auto* ZoneField = FindFProperty<FStructProperty>(Settings->GetClass(), TEXT("GameZoneId"));
			*ZoneField->ContainerPtrToValuePtr<FRPGId>(Settings) = FRPGId(TEXT("z.SequenceEncounterAutomation"));
			Group->bPersistWhenCleared = true;
			Group->EncounterId = TEXT("ClearedSequenceAmbush");
			auto* Provider = IEnemyEncounterProvider::Find(GroupWorld);
			if (!TestNotNull(TEXT("The game supplies its encounter save provider"), Provider)) { return false; }
			if (!TestTrue(TEXT("The scene encounter was already cleared"), Provider->ClearEnemyEncounter(*GroupWorld, Group->GetEncounterKey(), false)))
			{ return false; }
		}
		auto* Preview = F.World->SpawnActor<ABaseCharacter>();
		UE::IronicRPG::Tests::ConfigureCombatActor(*Preview);
		const FGuid Binding = MovieSceneHelpers::TryCreateCustomSpawnableBinding(F.Sequence.Get(), Preview);
		auto* Native = CastChecked<UMovieSceneSpawnableBindingBase>(
			static_cast<UMovieSceneSequence*>(F.Sequence.Get())->GetBindingReferences()->GetCustomBinding(Binding, 0));
		Native->SpawnOwnership = ESpawnOwnership::External;
		auto* Track = F.Sequence->GetMovieScene()->AddTrack<UMovieSceneSpawnTrack>(Binding);
		auto* Section = Track->CreateNewSection();
		Section->SetRange(TRange<FFrameNumber>(6000, 24000)); Track->AddSection(*Section);
		auto& GroupBinding = F.Idle->EnemyGroupBindings.AddDefaulted_GetRef();
		GroupBinding.BindingId = Binding;
		GroupBinding.EnemyGroupReference = Group;
		FDialogueStartContext Context;
		Context.SourceActor = Group;
		if (!TestTrue(TEXT("LS starts with an explicit group object"),
			F.Component->BeginDialogueWithContext(UNarrativeRuntimeTestDialogue::StaticClass(), Context))) { return false; }
		if (bForeignWorld)
		{
			TestFalse(TEXT("A cross-world group rejects playback before reservation"), F.Component->IsDialogueActive());
			TestEqual(TEXT("The other world's roster is never mutated"), Group->GetGroupProgress().PlannedCount, 0);
			GroupWorld->DestroyWorld(false); GEngine->DestroyWorldContext(GroupWorld);
			continue;
		}
		if (bPreviouslyCleared)
		{
			F.Enter(0.3f);
			if (!TestNotNull(TEXT("The scene still plays after its encounter was cleared"), F.Player())) { return false; }
			const auto Objects = F.Player()->GetBoundObjects(UE::MovieScene::FFixedObjectBindingID(Binding, MovieSceneSequenceID::Root));
			TestEqual(TEXT("The cleared group's Spawnable stays absent"), Objects.Num(), 0);
			TestEqual(TEXT("The cleared group has no spawn reservation"), Group->GetGroupProgress().PlannedCount, 0);
			continue;
		}
		TestEqual(TEXT("The unborn enemy is reserved before evaluation"), Group->GetGroupProgress().PlannedCount, 1);
		TestEqual(TEXT("The spawn track has not begun"), Group->GetGroupProgress().RegisteredCount, 0);
		TestTrue(TEXT("All node reservations exist before registration seals"), Group->GetGroupProgress().bRegistrationComplete);
		if (bSpawn)
		{
			F.Enter(0.3f);
			if (!TestNotNull(TEXT("Valid enemy Spawnable keeps playback active"), F.Player()))
			{ AddError(F.Component->LastDiagnostic); return false; }
			const auto Objects = F.Player()->GetBoundObjects(UE::MovieScene::FFixedObjectBindingID(Binding, MovieSceneSequenceID::Root));
			if (!TestEqual(TEXT("The selected enemy actually spawns"), Objects.Num(), 1)) { return false; }
			auto* Enemy = CastChecked<ABaseCharacter>(Objects[0]);
			TestEqual(TEXT("Actual spawn fulfills the exact reservation"), Group->GetGroupProgress().RegisteredCount, 1);
			UE::IronicRPG::Tests::DefeatCombatActor(*Enemy);
			TestEqual(TEXT("A real LS enemy's death is recorded"), Group->GetGroupProgress().DefeatedCount, 1);
		}
		F.Component->StopDialogue();
		TestEqual(TEXT("Only unfulfilled cancelled spawn reservations fail"), Group->GetGroupProgress().bHasMissingMembers, !bSpawn);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkStartDoesNotAdvanceTest, "IronicRPG.Narrative.Sequence.Marks.StartMarkDoesNotAdvance",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkStartDoesNotAdvanceTest::RunTest(const FString&)
{
	FFixture F;
	F.Idle->StartMarkID = TEXT("LoopStart");
	if (!TestTrue(TEXT("A sequence can start on a handoff mark"), F.Begin())) { return false; }
	TestEqual(TEXT("Initial positioning must not advance the dialogue"), F.Observer->OptionsCount, 0);
	TestFalse(TEXT("The sequence stays in the foreground after its initial seek"), F.Component->IsSequencePlayingInBackground());
	if (!TestNotNull(TEXT("The requested sequence is still playing"), F.Player())) { return false; }
	TestTrue(TEXT("The sequence player is running"), F.Player()->IsPlaying());
	TestEqual(TEXT("Playback starts at the exact selected mark"), F.Player()->GetCurrentTime().Time.FrameNumber.Value, 12000);
	F.Enter(0.2f);
	TestEqual(TEXT("Moving away from the start mark does not trigger it again"), F.Observer->OptionsCount, 0);
	F.Enter(0.4f);
	TestEqual(TEXT("A later loop arrival still advances dialogue"), F.Observer->OptionsCount, 1);
	F.Component->StopDialogue();
	F.Cut->OutputPins[0]->Connection = F.Choice->OutputPins[0]->Connection;
	if (!TestTrue(TEXT("The same start works before another Play Sequence node"), F.Begin())) { return false; }
	if (!TestNotNull(TEXT("The requested player survives the initial positioning"), F.Player())) { return false; }
	TestEqual(TEXT("Initial positioning must not replace the requested LS with its successor"),
		F.Player()->GetSequence(), static_cast<UMovieSceneSequence*>(F.Sequence.Get()));
	F.Enter(0.6f);
	if (TestNotNull(TEXT("An actual arrival starts the successor"), F.Player()))
	{ TestEqual(TEXT("The next LS starts only after reaching the handoff"), F.Player()->GetSequence(), static_cast<UMovieSceneSequence*>(F.Next.Get())); }
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkExplicitStartTest, "IronicRPG.Narrative.Sequence.Marks.ExplicitStartAndImmediateChain",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkExplicitStartTest::RunTest(const FString&)
{
	FFixture F;
	F.Idle->StartMarkID = TEXT("LoopStart");
	F.Begin();
	TestEqual(TEXT("The selected start mark does not notify on initial positioning"), F.Observer->OptionsCount, 0);
	TestEqual(TEXT("Exact point start"), F.Player()->GetCurrentTime().Time.FrameNumber.Value, 12000);
	F.Component->StopDialogue();
	F.Idle->StartMarkID = TEXT("Intro");
	FNarrativeMarkRule Jump;
	Jump.MarkID = TEXT("Intro");
	Jump.JumpToMarkID = TEXT("LoopEnd");
	F.Rules()->Rules.Add(Jump);
	F.Begin();
	TestEqual(TEXT("Intro jumps to End, whose own jump is processed too"), F.Player()->GetCurrentTime().Time.FrameNumber.Value, 12000);
	TestEqual(TEXT("A jump destination still notifies immediately"), F.Observer->OptionsCount, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkNoJumpTest, "IronicRPG.Narrative.Sequence.Marks.NoJumpContinuesTimeline",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkNoJumpTest::RunTest(const FString&)
{
	FFixture F;
	F.Rules()->Rules.Reset();
	F.Idle->StartMarkID = TEXT("LoopStart");
	F.Begin();
	TestEqual(TEXT("Unconfigured marker is just a point, not a range"), F.Player()->GetCurrentTime().Time.FrameNumber.Value, 12000);
	TestEqual(TEXT("No notification means Graph still waits"), F.Observer->OptionsCount, 0);
	F.Enter(0.2f);
	TestTrue(TEXT("Plays beyond the starting point"), F.Player() && F.Player()->GetCurrentTime().Time > FFrameTime(12000));
	F.Enter(0.5f);
	TestEqual(TEXT("Reaches sequence end instead of a section boundary"), F.Observer->OptionsCount, 1);
	TestNull(TEXT("Natural finish releases player"), F.Player());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkForwardJumpTest, "IronicRPG.Narrative.Sequence.Marks.ForwardJumpSkipsInterveningTracks",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkForwardJumpTest::RunTest(const FString&)
{
	FFixture F;
	F.Rules()->Rules.Reset();
	F.Sequence->GetMovieScene()->DeleteMarkedFrames();
	for (const auto Pair : { TPair<const TCHAR*, int32>(TEXT("Jump"), 6000), TPair<const TCHAR*, int32>(TEXT("Target"), 18000) })
	{
		FMovieSceneMarkedFrame Mark(FFrameNumber(Pair.Value));
		Mark.Label = Pair.Key;
		F.Sequence->GetMovieScene()->AddMarkedFrame(Mark);
	}
	FNarrativeMarkRule Rule;
	Rule.MarkID = TEXT("Jump");
	Rule.JumpToMarkID = TEXT("Target");
	F.Rules()->Rules.Add(Rule);
	auto* Track = F.Sequence->GetMovieScene()->AddTrack<UMovieSceneDialogueSubtitleTrack>();
	auto* Clip = CastChecked<UMovieSceneDialogueSubtitleSection>(Track->CreateNewSection());
	Clip->SetRange(TRange<FFrameNumber>(9000, 15000));
	Clip->Subtitle.Text = FText::FromString(TEXT("must be skipped"));
	Track->AddSection(*Clip);
	F.Begin();
	F.Enter(0.6f);
	TestEqual(TEXT("Jump happens at Jump mark arrival, before traversing the gap"), F.Player()->GetCurrentTime().Time.FrameNumber.Value, 18000);
	TestEqual(TEXT("Skipped subtitle never evaluated"), F.Observer->LineCount, 0);
	F.Enter(0.5f);
	TestEqual(TEXT("Target with no rule continues to sequence end"), F.Observer->OptionsCount, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDeletedSequenceMarkTest, "IronicRPG.Narrative.Sequence.Marks.DeletedMarkRecovery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDeletedSequenceMarkTest::RunTest(const FString&)
{
	FFixture F;
	auto* Scene = F.Sequence->GetMovieScene();
	Scene->DeleteMarkedFrame(Scene->FindMarkedFrameByLabel(TEXT("LoopStart")));
	F.Idle->StartMarkID = NAME_None;
	FDialogueSequenceMarkPlan Plan;
	FString Diagnostic;
	if (!TestTrue(TEXT("Clearing Start Mark allows playback despite the deleted mark's stored rule and jump"), F.Idle->ResolveMarkPlan(Plan, Diagnostic)))
	{
		AddError(Diagnostic);
		return false;
	}
	TestTrue(TEXT("The remaining marks have no jump to the deleted mark"), Plan.Marks.Num() == 2 && Plan.Marks.Last().JumpIndex == INDEX_NONE);
	TestTrue(TEXT("The dialogue starts"), F.Begin());
	F.Enter();
	F.Enter();
	TestNull(TEXT("The Sequence finishes instead of trying to jump to the deleted mark"), F.Player());
	TestEqual(TEXT("The Graph advances on normal completion"), F.Observer->OptionsCount, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkValidationTest, "IronicRPG.Narrative.Sequence.Marks.ValidationAndZeroTimeCycles",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkValidationTest::RunTest(const FString&)
{
	FFixture F;
	FDialogueSequenceMarkPlan Plan;
	FString Diagnostic;
	TestTrue(TEXT("End to distinct Start is a valid time-advancing loop"), F.Idle->ResolveMarkPlan(Plan, Diagnostic));
	F.Rules()->Rules[1].JumpToMarkID = TEXT("LoopEnd");
	TestFalse(TEXT("Self-jump is a zero-time cycle, not a playable loop"), F.Idle->ResolveMarkPlan(Plan, Diagnostic));
	F.Rules()->Rules[1].JumpToMarkID = TEXT("LoopStart");
	F.Rules()->Rules[0].JumpToMarkID = TEXT("LoopEnd");
	TestFalse(TEXT("Immediate A to B to A jump chain rejected"), F.Idle->ResolveMarkPlan(Plan, Diagnostic));
	F.Rules()->Rules[0].JumpToMarkID = NAME_None;
	F.Rules()->Rules[1].JumpToMarkID = TEXT("Deleted");
	TestTrue(TEXT("A deleted jump target is treated as no jump"), F.Idle->ResolveMarkPlan(Plan, Diagnostic));
	TestEqual(TEXT("The remaining rule no longer jumps"), Plan.Marks.Last().JumpIndex, INDEX_NONE);
	F.Rules()->Rules[1].JumpToMarkID = TEXT("LoopStart");
	F.Idle->StartMarkID = TEXT("Missing");
	TestFalse(TEXT("Missing start never silently starts at zero"), F.Idle->ResolveMarkPlan(Plan, Diagnostic));
	F.Idle->StartMarkID = NAME_None;
	F.Rules()->Rules[0].bAdvanceDialogueOnReach = false;
	TestTrue(TEXT("Unnotified timed loop remains authorable"), F.Idle->ResolveMarkPlan(Plan, Diagnostic));
	TestTrue(TEXT("Compiler can warn about an unnotified infinite wait"), Plan.bUnnotifiedCycle);
	FMovieSceneMarkedFrame Duplicate(FFrameNumber(3000));
	Duplicate.Label = TEXT("LoopStart");
	F.Sequence->GetMovieScene()->AddMarkedFrame(Duplicate);
	TestFalse(TEXT("Duplicate native ID rejected"), F.Idle->ResolveMarkPlan(Plan, Diagnostic));
	F.Begin();
	TestEqual(TEXT("Invalid plan fails before UI"), F.Observer->LastReason, ENarrativeEndReason::Failed);
	TestEqual(TEXT("No UI from invalid plan"), F.Observer->OptionsCount, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkBackgroundTest, "IronicRPG.Narrative.Sequence.Marks.FiniteBackgroundDoesNotAdvanceForeground",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkBackgroundTest::RunTest(const FString&)
{
	FFixture F;
	F.Rules()->Rules[1].JumpToMarkID = NAME_None;
	F.Cut->OutputPins[0]->Connection = F.After->InputPin;
	F.Begin();
	F.Enter();
	TestTrue(TEXT("Mark hands off before finite playback ends"), F.Component->IsSequencePlayingInBackground());
	FDialogueSequenceSubtitle Subtitle;
	Subtitle.Text = FText::FromString(TEXT("must not overwrite foreground"));
	TestFalse(TEXT("Background subtitles suppressed"), UNarrativeSequenceLibrary::ShowDialogueSubtitle(F.Player(), Subtitle));
	F.Enter();
	TestNull(TEXT("Finite background ends"), F.Player());
	TestEqual(TEXT("Foreground line remains waiting"), F.Component->GetPlaybackState(), ENarrativePlaybackState::WaitingForAdvance);
	TestEqual(TEXT("No double handoff"), F.Observer->LineCount, 1);
	F.Component->AdvanceDialogue();
	TestEqual(TEXT("Whole Dialogue finishes only through foreground"), F.Observer->EndCount, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkCancellationTest, "IronicRPG.Narrative.Sequence.Marks.PendingCancellationAndReentry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkCancellationTest::RunTest(const FString&)
{
	for (bool bPending : { true, false })
	{
		FFixture F;
		if (!bPending)
		{
			F.Cut->OnNodeFinished.AddDynamic(F.Observer.Get(), &UNarrativeRuntimeObserver::NodeEvent);
			F.Observer->OnNodeEvent = [&F] { F.Component->StopDialogue(); };
		}
		F.Begin();
		TStrongObjectPtr<ULevelSequencePlayer> A(F.Player());
		if (!A) { return false; }
		A->Update(0.6f);
		if (auto Runner = A->GetEvaluationTemplate().GetRunner()) { Runner->Flush(); }
		if (bPending) { F.Component->StopDialogue(); }
		FTSTicker::GetCoreTicker().Tick(0.01f);
		TestNull(TEXT("Cancellation cannot restart pending mark playback"), F.Player());
		TestEqual(TEXT("Cancelled once"), F.Observer->EndCount, 1);
		TestEqual(TEXT("Pending notification cannot open options"), F.Observer->OptionsCount, 0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkCameraTest, "IronicRPG.Narrative.Sequence.Marks.CameraHandoffAndRestore",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkCameraTest::RunTest(const FString&)
{
	FFixture F;
	FCameraSetup Cameras(F);
	Cameras.Begin();
	F.Enter();
	F.Enter();
	TestEqual(TEXT("Backward jump retains Sequence camera"), Cameras.PC->GetViewTarget(), static_cast<AActor*>(Cameras.CameraA));
	F.Component->SelectOption(F.Options->Options[0].OptionGuid);
	TestEqual(TEXT("Replacement camera takes over"), Cameras.PC->GetViewTarget(), static_cast<AActor*>(Cameras.CameraB));
	F.Component->StopDialogue();
	TestEqual(TEXT("Original view restored"), Cameras.PC->GetViewTarget(), static_cast<AActor*>(Cameras.Original));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarkFrameLockedTest, "IronicRPG.Narrative.Sequence.Marks.FrameLockedAndNativePositionChanges",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMarkFrameLockedTest::RunTest(const FString&)
{
	FFixture F;
	F.Sequence->GetMovieScene()->SetEvaluationType(EMovieSceneEvaluationType::FrameLocked);
	FDialogueSequenceMarkPlan Plan;
	FString Diagnostic;
	TestTrue(TEXT("Native marks resolve in display frames for Frame Locked"), F.Idle->ResolveMarkPlan(Plan, Diagnostic));
	TestEqual(TEXT("Display rate preserved"), Plan.Rate, FFrameRate(24, 1));
	TestEqual(TEXT("Mark point converted"), Plan.Marks[1].Frame, 12);
	F.Sequence->GetMovieScene()->SetMarkedFrame(1, FFrameNumber(12001));
	TestFalse(TEXT("Misaligned locked mark diagnosed"), F.Idle->ResolveMarkPlan(Plan, Diagnostic));
	F.Sequence->GetMovieScene()->SetMarkedFrame(1, FFrameNumber(13000));
	TestTrue(TEXT("Dragging native point is picked up on next playback"), F.Idle->ResolveMarkPlan(Plan, Diagnostic));
	TestEqual(TEXT("Updated point"), Plan.Marks[1].Frame, 13);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FReplaceableReplayIdentityTest, "IronicRPG.Narrative.Sequence.ReplaceableReplayIdentity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FReplaceableReplayIdentityTest::RunTest(const FString&)
{
	FFixture F;
	CastChecked<APlayerController>(F.Component->GetOwner())->SetAsLocalPlayerController();
	const FGuid SpeakerGuid = FGuid::NewGuid();
	FSpeakerData Speaker; Speaker.SpeakerGuid = SpeakerGuid; Speaker.SpeakerSource = ESpeakerSource::LiteralName;
	auto* Definition = GetMutableDefault<UNarrativeRuntimeTestDialogue>();
	TGuardValue<TArray<FSpeakerData>> Guard(Definition->Speakers, TArray<FSpeakerData>{Speaker});
	auto* Existing = F.World->SpawnActor<AActor>();
	auto* Preview = F.World->SpawnActor<AActor>();
	const FGuid Binding = NarrativeSequenceTestBindings::AddReplaceable(*F.Sequence, *Preview, TEXT("Reusable"));
	F.Idle->SpeakerAssignments.Add(TEXT("Reusable"), SpeakerGuid);
	auto* IntroInfo = NewObject<UNarrativeDialogueNodeInfo>();
	IntroInfo->DialogueLine.DialogueText = FText::FromString(TEXT("Before replay"));
	auto* IntroNode = F.Add(IntroInfo);
	F.Graph->EntryNode->OutputPins[0]->Connection = IntroNode->InputPin;
	IntroNode->OutputPins[0]->Connection = F.Cut->InputPin;
	auto* Trigger = F.World->SpawnActor<ADialogueTrigger>();
	Trigger->DialogueClass = UNarrativeRuntimeTestDialogue::StaticClass();
	Trigger->StartMode = EDialogueStartMode::Default;
	Trigger->SpeakerBindings.Reset();
	auto& SceneBinding = Trigger->SpeakerBindings.AddDefaulted_GetRef();
	SceneBinding.SpeakerGuid = SpeakerGuid; SceneBinding.Actor = Existing;
	for (FName Mark : { FName(TEXT("Intro")), FName(TEXT("LoopStart")) })
	{
		F.Idle->StartMarkID = Mark;
		if (!TestTrue(TEXT("The same LS starts from the selected mark"), Trigger->TryStartDialogue(CastChecked<APlayerController>(F.Component->GetOwner()))))
		{ return false; }
		F.Component->GetActiveDialogue()->Speakers.Add(Speaker);
		F.Component->AdvanceDialogue();
		if (!TestNotNull(TEXT("The LS player is available"), F.Player())) { return false; }
		const auto Objects = F.Player()->GetBoundObjects(UE::MovieScene::FFixedObjectBindingID(Binding, MovieSceneSequenceID::Root));
		TestTrue(TEXT("Both players override the binding to exactly the same scene Actor"), Objects == TArray<UObject*>{Existing});
		F.Component->StopDialogue();
		TestTrue(TEXT("LS retirement does not destroy the reused Actor"), IsValid(Existing) && !Existing->IsActorBeingDestroyed());
	}
	return true;
}

#endif

