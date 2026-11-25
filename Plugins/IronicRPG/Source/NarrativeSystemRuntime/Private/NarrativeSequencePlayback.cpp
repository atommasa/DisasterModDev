// Copyright Ironic Studio. All Rights Reserved.

#include "NarrativeSystemComponent.h"
#include "NarrativeSequenceCallbacks.h"
#include "NarrativeQTERequest.h"
#include "NarrativeRuntimeGraph.h"
#include "Narrative/Dialogue.h"
#include "Narrative/NarrativeCameraDirector.h"
#include "Nodes/NarrativeCutsceneNodeInfo.h"
#include "Containers/Ticker.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "LevelSequenceActor.h"
#include "LevelSequencePlayer.h"
#include "UObject/StrongObjectPtr.h"

FName UNarrativeSystemComponent::GetActiveSequenceMark() const
{
	if (!SequencePlayer) { return NAME_None; }
	const FFrameTime Time = SequencePlayer->GetCurrentTime().Time;
	FName ID;
	for (const auto& Mark : SequenceMarkPlan.Marks)
	{
		if (FFrameTime(Mark.Frame) > Time) { break; }
		ID = Mark.ID;
	}
	return ID;
}

void UNarrativeSystemComponent::StartCutscene(const UNarrativeCutsceneNodeInfo* Info)
{
 auto FailStart = [this, Info](const FString& Diagnostic)
 {
  FNarrativeNodeEventData Event;
  Event.EventType = ENarrativeSequenceEventType::Failed;
  if (NotifyNodeEvent(const_cast<UNarrativeCutsceneNodeInfo*>(Info), Event)) { Finish(ENarrativeEndReason::Failed, Diagnostic); }
 };
	if (GetInteractionMode() == EDialogueInteractionMode::FreeMovement)
	{
		FailStart(TEXT("Cutscene requires an explicit Focused interaction mode."));
		return;
	}
	FString Diagnostic;
	FDialogueSequenceMarkPlan Plan;
	TArray<FDialogueSequenceSpeakerBinding> SpeakerPlan;
	if (!GetWorld() || !Info->Cutscene || !Info->ResolveMarkPlan(Plan, Diagnostic) || !Info->ResolveSpeakerBindings(ActiveDialogue, SpeakerPlan, Diagnostic))
	{
		FailStart(Diagnostic.IsEmpty() ? TEXT("Cutscene requires a world and a LevelSequence.") : Diagnostic);
		return;
	}
	const uint64 PresentationRequest = Generation;
	ReleaseDialogueWidget(ENarrativeEndReason::Cancelled, TEXT("Sequence is taking over presentation."));
	if (Generation != PresentationRequest || !IsDialogueActive()) { return; }
	ALevelSequenceActor* Actor = nullptr;
	TStrongObjectPtr<ULevelSequencePlayer> Player(
		ULevelSequencePlayer::CreateLevelSequencePlayer(GetWorld(), Info->Cutscene, FMovieSceneSequencePlaybackSettings(), Actor));
	TStrongObjectPtr<ALevelSequenceActor> PreparedActor(Actor);
	if (!Player.IsValid() || !Actor)
	{
		if (Actor) { Actor->Destroy(); }
		FailStart(TEXT("Could not create the Cutscene player."));
		return;
	}
	if (Actor) { Actor->SetOwner(Cast<APlayerController>(GetOwner())); }
	const uint64 NodeRequest = Generation;
	ReleaseCutscene(false);
	if (NodeRequest != Generation || State != ENarrativePlaybackState::Executing)
	{
		if (Actor) { Actor->Destroy(); }
		return;
	}
	if (!BindReplaceableSequenceSpeakers(*Actor, SpeakerPlan, Diagnostic))
	{
		Actor->Destroy();
		FailStart(Diagnostic);
		return;
	}
	SequencePlayer = Player.Get();
	SequenceActor = Actor;
	SequenceMarkPlan = MoveTemp(Plan);
	SequenceSpeakerPlan = MoveTemp(SpeakerPlan);
	SequenceOwnerNode = CurrentNode;
	if (const auto* Controller = Cast<APlayerController>(GetOwner())) { SequenceEntryView = Controller->GetViewTarget(); }
	State = ENarrativePlaybackState::PlayingCutscene;
	if (CameraDirector) { CameraDirector->SuspendForCutscene(); }
	SequenceCallbacks = NewObject<UNarrativeSequenceCallbacks>(this);
	SequenceCallbacks->Component = this;
	SequenceCallbacks->Request = SequenceRequest;
	SequenceCallbacks->Player = Player.Get();
	Player->OnFinished.AddDynamic(SequenceCallbacks.Get(), &UNarrativeSequenceCallbacks::Finished);
	Player->OnStop.AddDynamic(SequenceCallbacks.Get(), &UNarrativeSequenceCallbacks::Stopped);
	Player->OnPause.AddDynamic(SequenceCallbacks.Get(), &UNarrativeSequenceCallbacks::Paused);
	SequenceUpdatedHandle = Player->OnSequenceUpdated().AddUObject(this, &UNarrativeSystemComponent::RefreshSequenceEvaluation);
	Player->SetFrameRate(SequenceMarkPlan.Rate);
	Player->SetFrameRange(SequenceMarkPlan.PlaybackStart, SequenceMarkPlan.PlaybackEnd - SequenceMarkPlan.PlaybackStart);
	const uint64 StartedRequest = SequenceRequest;
	if (!PrepareSequenceEnemyGroups(*Info, Diagnostic))
	{
		if (NodeRequest == Generation && IsDialogueActive()) { FailStart(Diagnostic); }
		return;
	}
 if (!NotifyNodeEvent(CurrentNode->NodeInfo) || StartedRequest != SequenceRequest) { return; }
 // An explicitly selected start mark positions playback; its first notification is not a playback arrival.
 ContinueSequenceAtMark(StartedRequest, Player.Get(), SequenceMarkPlan.StartIndex, Info->StartMarkID.IsNone());
}

void UNarrativeSystemComponent::QueueSequenceTransition(uint64 Request, ULevelSequencePlayer* Source)
{
	const int32 Index = SequencePendingMark;
	if (Request != SequenceRequest || !Source || Source != SequencePlayer || !IsDialogueActive() || bFinishing || bEndingPlay ||
		!SequenceMarkPlan.Marks.IsValidIndex(Index) || Source->GetCurrentTime().Time < FFrameTime(SequenceMarkPlan.Marks[Index].Frame) ||
		SequenceTransitionTickHandle.IsValid()) { return; }
	TWeakObjectPtr<UNarrativeSystemComponent> WeakThis(this);
	TWeakObjectPtr<ULevelSequencePlayer> WeakPlayer(Source);
	// The native pause completes evaluation first; jumps never reenter the evaluation runner.
	SequenceTransitionTickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakThis, WeakPlayer, Request, Index](float)
	{
		if (auto* Component = WeakThis.Get(); Component && Component->SequenceRequest == Request && WeakPlayer.IsValid())
		{
			Component->SequenceTransitionTickHandle.Reset();
			if (Component->SequencePlayer == WeakPlayer.Get() && WeakPlayer->IsPaused() && Component->SequencePendingMark == Index)
			{
				Component->ContinueSequenceAtMark(Request, WeakPlayer.Get(), Index, true);
			}
		}
		return false;
	}));
}

void UNarrativeSystemComponent::ContinueSequenceAtMark(uint64 Request, ULevelSequencePlayer* Source, int32 Index, bool bAllowInitialAdvance)
{
	FScopedDialogueOperation Operation(*this);
	if (Request != SequenceRequest || !Source || Source != SequencePlayer || !IsDialogueActive() || bFinishing || bEndingPlay) { return; }
	TStrongObjectPtr<UNarrativeSystemComponent> Self(this);
	TStrongObjectPtr<UDialogue> Session(ActiveDialogue);
	TStrongObjectPtr<UNarrativeRuntimeGraph> Graph(ActiveGraph);
	TStrongObjectPtr<ULevelSequencePlayer> Player(Source);
	const uint64 NodeRequest = Generation;
	const bool bWasPumping = bPumping;
	bool bAdvance = false;
 FName HandoffMark;
	{
		TGuardValue<bool> Guard(bPumping, true);
		int32 Frame = SequenceMarkPlan.StartFrame;
		int32 InstantJumps = 0;
		while (SequenceMarkPlan.Marks.IsValidIndex(Index))
		{
			if (++InstantJumps > SequenceMarkPlan.Marks.Num())
			{
				Finish(ENarrativeEndReason::Failed, TEXT("Narrative mark zero-time jump cycle detected during playback."));
				return;
			}
			const FDialogueSequenceMark Mark = SequenceMarkPlan.Marks[Index];
			Frame = Mark.Frame;
			bSequenceIdleLoop = Mark.bInCycle;
			if (bAllowInitialAdvance && Mark.bAdvance && !bSequenceGraphYielded)
			{
				if (CurrentNode != SequenceOwnerNode.Get())
				{
					Finish(ENarrativeEndReason::Failed, TEXT("A mark cannot advance a Graph node this player does not own."));
					return;
				}
				bSequenceGraphYielded = bAdvance = true;
    HandoffMark = Mark.ID;
				SubtitleSections.Reset();
				if (bSequenceSubtitlePresented) { CurrentLine = FDialogueLine(); ClearLinePresentation(); }
				if (Request != SequenceRequest || NodeRequest != Generation) { return; }
			}
			if (Mark.JumpIndex == INDEX_NONE) { break; }
			Index = Mark.JumpIndex;
			// Jump destinations are arrivals and retain their normal rules, including dialogue handoff.
			bAllowInitialAdvance = true;
		}
		SequencePendingMark = INDEX_NONE;
		Player->SetPlaybackPosition(FMovieSceneSequencePlaybackParams(FFrameTime(Frame), EUpdatePositionMethod::Jump));
		if (Request != SequenceRequest || NodeRequest != Generation) { return; }
		RefreshSequenceSpeakers(*Player);
		RefreshSequenceEnemyGroups(*Player);
		if (Request != SequenceRequest || NodeRequest != Generation) { return; }
		for (int32 Candidate = 0; Candidate < SequenceMarkPlan.Marks.Num(); ++Candidate)
		{
			const auto& Mark = SequenceMarkPlan.Marks[Candidate];
			if (Mark.Frame > Frame && (Mark.JumpIndex != INDEX_NONE || (Mark.bAdvance && !bSequenceGraphYielded)))
			{
				SequencePendingMark = Candidate;
				break;
			}
		}
		if (SequencePendingMark != INDEX_NONE)
		{
			FMovieSceneSequencePlayToParams Params;
			Player->PlayTo(FMovieSceneSequencePlaybackParams(
				FFrameTime(SequenceMarkPlan.Marks[SequencePendingMark].Frame), EUpdatePositionMethod::Play), Params);
		}
		else { Player->Play(); }
		if (Request != SequenceRequest || NodeRequest != Generation) { return; }
		if (bAdvance)
		{
			FNarrativeNodeEventData Event;
   Event.EventType = ENarrativeSequenceEventType::GraphYielded;
   Event.MarkID = HandoffMark;
   if (!NotifyNodeEvent(CurrentNode->NodeInfo, Event) || Request != SequenceRequest) { return; }
   State = ENarrativePlaybackState::Executing;
   FollowOutput(0);
		}
	}
	if (bAdvance && !bWasPumping) { Pump(); }
}

void UNarrativeSystemComponent::ReleaseCutscene(bool bResumeCamera, ENarrativeSequenceEventType Result)
{
 TStrongObjectPtr<UNarrativeSystemComponent> Self(this);
 TStrongObjectPtr<UDialogue> Session(ActiveDialogue);
 TGuardValue<bool> Guard(bPumping, true);
	TStrongObjectPtr<ULevelSequencePlayer> Player(SequencePlayer);
	TStrongObjectPtr<ALevelSequenceActor> Actor(SequenceActor);
	TStrongObjectPtr<UNarrativeSequenceCallbacks> Callbacks(SequenceCallbacks);
 TStrongObjectPtr<UNarrativeNodeInfo> OwnerInfo(SequenceOwnerNode.IsValid() ? SequenceOwnerNode->NodeInfo : nullptr);
	const auto EntryView = SequenceEntryView;
	const auto ExitView = SequenceExitView;
	const auto ExitPOV = MoveTemp(SequenceExitPOV);
	SequenceEntryView.Reset();
	SequenceExitView.Reset();
	SequenceExitPOV.Reset();
	if (ActiveQTE && Player) { ActiveQTE->SequenceRetiring(Player.Get(), Result); }
	const uint64 RetiredRequest = ++SequenceRequest;
 SequencePlayer = nullptr;
	SequenceActor = nullptr;
	SequenceCallbacks = nullptr;
	bSequenceIdleLoop = bSequenceGraphYielded = false;
	SequenceMarkPlan = {};
	SequencePendingMark = INDEX_NONE;
	SequenceOwnerNode.Reset();
	FTSTicker::RemoveTicker(SequenceTransitionTickHandle);
	SequenceTransitionTickHandle.Reset();
	if (Player)
	{
		Player->OnSequenceUpdated().Remove(SequenceUpdatedHandle);
		Player->OnFinished.RemoveDynamic(Callbacks.Get(), &UNarrativeSequenceCallbacks::Finished);
		Player->OnStop.RemoveDynamic(Callbacks.Get(), &UNarrativeSequenceCallbacks::Stopped);
		Player->OnPause.RemoveDynamic(Callbacks.Get(), &UNarrativeSequenceCallbacks::Paused);
	}
	SequenceUpdatedHandle.Reset();
	ReleaseSequenceEnemyGroups();
	ReleaseSequenceSpeakers();
	SubtitleSections.Reset();
	if (bSequenceSubtitlePresented) { CurrentLine = FDialogueLine(); ClearLinePresentation(); }
	if (Player) { Player->Stop(); }
	if (Actor) { Actor->Destroy(); }
	if (Player && bResumeCamera && RetiredRequest == SequenceRequest)
	{
		const auto* Handoff = Result == ENarrativeSequenceEventType::Completed ? Cast<UNarrativeCutsceneNodeInfo>(OwnerInfo.Get()) : nullptr;
		const auto* Controller = Cast<APlayerController>(GetOwner());
		const AActor* NativeTarget = Callbacks ? Callbacks->NativeGameplayBlendTarget.Get() : nullptr;
		if (Handoff && Handoff->ExitCameraTarget == EDialogueSequenceExitCamera::Gameplay && NativeTarget && Controller &&
			Controller->GetPawn() == NativeTarget && Controller->GetViewTarget() == NativeTarget)
		{
			// Commit the native tail's completed view and release the director's suspension.
			if (CameraDirector) { CameraDirector->ResumeAfterCutscene(true); }
		}
		else { HandoffSequenceCamera(Handoff, EntryView.Get(), ExitView.Get(), ExitPOV); }
	}
 if (OwnerInfo)
 {
  FNarrativeNodeEventData Event;
  Event.EventType = Result;
  NotifyNodeEvent(OwnerInfo.Get(), Event);
 }
}

void UNarrativeSystemComponent::HandleCutsceneFinished(uint64 Request, ULevelSequencePlayer* Source)
{
	FScopedDialogueOperation Operation(*this);
	if (Request != SequenceRequest || !Source || Source != SequencePlayer || !IsDialogueActive()) { return; }
	TStrongObjectPtr<UNarrativeSystemComponent> Self(this);
	TStrongObjectPtr<UDialogue> Session(ActiveDialogue);
	TStrongObjectPtr<UNarrativeRuntimeGraph> Graph(ActiveGraph);
	if (SequencePendingMark != INDEX_NONE)
	{
		Finish(ENarrativeEndReason::Failed, TEXT("Sequence finished before reaching its pending narrative mark."));
		return;
	}
	if (bSequenceGraphYielded) { ReleaseCutscene(true, ENarrativeSequenceEventType::Completed); return; }
	if (State != ENarrativePlaybackState::PlayingCutscene) { return; }
	const uint64 NodeRequest = Generation;
	const bool bWasPumping = bPumping;
	{
		TGuardValue<bool> Guard(bPumping, true);
		State = ENarrativePlaybackState::Executing;
		ReleaseCutscene(true, ENarrativeSequenceEventType::Completed);
		if (Generation != NodeRequest || State != ENarrativePlaybackState::Executing) { return; }
		FollowOutput(0);
	}
	if (!bWasPumping) { Pump(); }
}

void UNarrativeSystemComponent::HandleCutsceneStopped(uint64 Request, ULevelSequencePlayer* Source)
{
	if (Request != SequenceRequest || !Source || Source != SequencePlayer || !IsDialogueActive()) { return; }
	TWeakObjectPtr<UNarrativeSystemComponent> WeakThis(this);
	TWeakObjectPtr<ULevelSequencePlayer> StoppedPlayer(Source);
	// Natural completion broadcasts OnStop before OnFinished. The presentation identity survives Graph transitions.
	FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakThis, StoppedPlayer, Request](float)
	{
		if (auto* Component = WeakThis.Get(); Component && Component->SequenceRequest == Request &&
			Component->IsDialogueActive() && Component->SequencePlayer == StoppedPlayer.Get())
		{
			Component->Finish(ENarrativeEndReason::Cancelled, TEXT("Cutscene was stopped externally."));
		}
		return false;
	}));
}
