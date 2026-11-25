// Copyright Ironic Studio. All Rights Reserved.

#include "NarrativeSystemComponent.h"
#include "NarrativeDialogueAnimation.h"
#include "Nodes/NarrativeDialogueNodeInfo.h"
#include "NarrativeRuntimeGraph.h"
#include "Narrative/Dialogue.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "UObject/StrongObjectPtr.h"

bool UNarrativeSystemComponent::StartDialogueAnimation(const UNarrativeDialogueNodeInfo* Info)
{
	WaitingAnimation.Reset();
	const FDialogueAnimationSettings Settings = Info->GetAnimationSettings();
	if (Settings.Montage.IsNull()) { return true; }
	AActor* Actor = nullptr;
	if (Settings.Target == EDialogueAnimationTarget::CurrentSpeaker) { Actor = GetCurrentSpeakerActor(); }
	else if (Settings.Target == EDialogueAnimationTarget::Speaker) { Actor = GetSpeakerActor(Settings.SpeakerGuid); }
	else if (Settings.Target == EDialogueAnimationTarget::Player)
	{
		if (const auto* Controller = Cast<APlayerController>(GetOwner())) { Actor = Controller->GetPawn(); }
	}
	TStrongObjectPtr<UNarrativeDialogueAnimation> Player(NewObject<UNarrativeDialogueAnimation>(this));
	DialogueAnimations.Add(Player.Get());
	if (Settings.bWaitForCompletion) { WaitingAnimation = Player.Get(); }
	Player->OnFinished.AddUObject(this, &UNarrativeSystemComponent::HandleDialogueAnimationFinished);
	const uint64 Request = Generation;
	const bool bAccepted = Player->Start(Actor, Settings);
	if (Generation != Request) { return false; }
	if (!bAccepted)
	{
		Finish(ENarrativeEndReason::Failed, Player->GetDiagnostic());
		return false;
	}
	return true;
}

void UNarrativeSystemComponent::CompleteDialogueNode()
{
	if (!NotifyDialogueEvent(EDialogueEventType::Finishes)) { return; }
	FollowOutput(0);
}

void UNarrativeSystemComponent::HandleDialogueAnimationFinished(UNarrativeDialogueAnimation* Player)
{
	FScopedDialogueOperation Operation(*this);
	if (!DialogueAnimations.Contains(Player)) { return; }
	TStrongObjectPtr<UNarrativeSystemComponent> Self(this);
	TStrongObjectPtr<UDialogue> Session(ActiveDialogue);
	TStrongObjectPtr<UNarrativeRuntimeGraph> Graph(ActiveGraph);
	const bool bWasWaiting = WaitingAnimation.Get() == Player;
	if (bWasWaiting) { WaitingAnimation.Reset(); }
	DialogueAnimations.Remove(Player);
	const EDialogueAnimationResult Result = Player->GetResult();
	if (!bWasWaiting)
	{
		// Detached actions cannot terminate a later node when another gameplay action interrupts them.
		if (Result == EDialogueAnimationResult::Failed) { LastDiagnostic = Player->GetDiagnostic(); }
		return;
	}
	if (Result != EDialogueAnimationResult::Completed)
	{
		Finish(Result == EDialogueAnimationResult::Interrupted ? ENarrativeEndReason::Cancelled : ENarrativeEndReason::Failed,
			Player->GetDiagnostic());
		return;
	}
	if (State != ENarrativePlaybackState::PlayingAnimation) { return; }
	const bool bWasPumping = bPumping;
	{
		TGuardValue<bool> Guard(bPumping, true);
		State = ENarrativePlaybackState::Executing;
		CompleteDialogueNode();
	}
	if (!bWasPumping) { Pump(); }
}

void UNarrativeSystemComponent::ReleaseDialogueAnimations()
{
	WaitingAnimation.Reset();
	TArray<TStrongObjectPtr<UNarrativeDialogueAnimation>> Players;
	for (const auto& Player : DialogueAnimations) { if (Player) { Players.Emplace(Player.Get()); } }
	DialogueAnimations.Reset();
	for (const auto& Player : Players) { Player->Cancel(); }
}
