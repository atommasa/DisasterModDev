// Copyright Ironic Studio. All Rights Reserved.
#include "QuestInstance.h"
#include "DialogueTrigger.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Narrative/Dialogue.h"
#include "Narrative/DialogueSubsystem.h"
#include "NarrativeSystemComponent.h"

void UQuestInstance::EnterPlayDialogue(const FQuestCompiledNode& Node)
{
	UObject* Source = Context.Get();
	UWorld* World = ExecutionWorld.Get();
	UGameInstance* Game = World->GetGameInstance();
	APlayerController* Player = Cast<APlayerController>(Source);
	if (const APawn* Pawn = Cast<APawn>(Source)) { Player = Cast<APlayerController>(Pawn->GetController()); }
	if (!Player && Game->GetNumLocalPlayers() == 1) { Player = Game->GetFirstLocalPlayerController(World); }

	UNarrativeSystemComponent* Narrative = IsValid(Player) && Player->IsLocalController() && Player->GetWorld() == World
		? Player->FindComponentByClass<UNarrativeSystemComponent>() : nullptr;
	UDialogueSubsystem* Service = Game->GetSubsystem<UDialogueSubsystem>();
	if (!IsValid(Narrative) || !Service)
	{
		ResolveDialogue(EQuestFlowOutput::Failed, TEXT("Play Dialogue requires a local player with a Narrative component."));
		return;
	}
	if (Narrative->IsDialogueActive())
	{
		ResolveDialogue(EQuestFlowOutput::Failed, TEXT("Play Dialogue could not start because the player is already in a Dialogue."));
		return;
	}

	ADialogueTrigger* Trigger = Cast<ADialogueTrigger>(Source);
	if (Trigger && Trigger->DialogueClass != Node.DialogueClass) { Trigger = nullptr; }
	if (!Trigger && DialogueSourceClass && DialogueSourceClass == Node.DialogueClass)
	{
		Trigger = DialogueSourceTrigger.Get();
		if (!IsValid(Trigger) || Trigger->IsActorBeingDestroyed() || Trigger->GetWorld() != World || Trigger->DialogueClass != Node.DialogueClass)
		{
			ResolveDialogue(EQuestFlowOutput::Failed, TEXT("Play Dialogue lost the granting Dialogue Trigger or its matching scene configuration."));
			return;
		}
	}

	const TWeakObjectPtr<UQuestInstance> WeakQuest(this);
	const TWeakObjectPtr<ADialogueTrigger> WeakTrigger(Trigger);
	const TWeakObjectPtr<APlayerController> WeakPlayer(Player);
	const TWeakObjectPtr<UNarrativeSystemComponent> WeakNarrative(Narrative);
	const TWeakObjectPtr<UDialogueSubsystem> WeakService(Service);
	const FGuid NodeId = CurrentNodeId;
	const bool bUseTrigger = Trigger != nullptr;
	const auto IsCurrent = [WeakQuest, NodeId]()
	{
		const UQuestInstance* Quest = WeakQuest.Get();
		return Quest && Quest->Status == EQuestStatus::Active && !Quest->bFinishRequested &&
			Quest->CurrentNodeId == NodeId && Quest->IsContextValid();
	};
	auto Start = [WeakQuest, WeakTrigger, WeakPlayer, WeakNarrative, WeakService, IsCurrent, bUseTrigger, NodeId](bool bPrepared)
	{
		if (!IsCurrent()) { return; }
		TStrongObjectPtr<UQuestInstance> Quest(WeakQuest.Get());
		UNarrativeSystemComponent* Component = WeakNarrative.Get();
		UDialogueSubsystem* Progress = WeakService.Get();
		ADialogueTrigger* SourceTrigger = WeakTrigger.Get();
		const FQuestCompiledNode* Current = Quest->FindNode(NodeId);
		if (!bPrepared || !Component || !Progress || !Current ||
			(bUseTrigger && (!SourceTrigger || SourceTrigger->DialogueClass != Current->DialogueClass)))
		{
			Quest->ResolveDialogue(EQuestFlowOutput::Failed, TEXT("Play Dialogue could not prepare its required party speakers."));
			Quest->Pump();
			return;
		}
		Quest->DialogueService = Progress;
		Quest->DialogueComponent = Component;
		Progress->OnDialogueEnded.AddDynamic(Quest.Get(), &UQuestInstance::HandleDialogueEnded);
		FDialogueStartContext StartContext;
		StartContext.StartSelection = Current->DialogueStart;
		StartContext.SourceActor = Cast<AActor>(Quest->GetContextObject());
		const bool bAccepted = SourceTrigger
			? SourceTrigger->TryStartDialogueWithSelection(WeakPlayer.Get(), Current->DialogueStart, Quest->DialoguePlaybackId)
			: Component->BeginDialogueWithContext(Current->DialogueClass, StartContext, Quest->DialoguePlaybackId);
		if (!bAccepted && IsCurrent())
		{
			const FString Diagnostic = Component->LastDiagnostic;
			Quest->ResolveDialogue(EQuestFlowOutput::Failed,
				Diagnostic.IsEmpty() ? TEXT("The Narrative component rejected Play Dialogue.") : Diagnostic);
			Quest->Pump();
		}
	};
	if (Trigger) { Trigger->PrepareDialogueParty(Player, MoveTemp(Start), IsCurrent); }
	else { Start(true); }
}

void UQuestInstance::HandleDialogueEnded(const FDialoguePlaybackInfo& Playback, ENarrativeEndReason Reason, const FString& Diagnostic)
{
	UWorld* World = ExecutionWorld.Get();
	if (!World || Status != EQuestStatus::Active || bFinishRequested || !DialoguePlaybackId.IsValid() || Playback.PlaybackId != DialoguePlaybackId ||
		Playback.Component != DialogueComponent.Get())
	{ return; }

	const auto Output = Reason == ENarrativeEndReason::Completed ? EQuestFlowOutput::Next : EQuestFlowOutput::Failed;
	const FString ResultDiagnostic = Reason == ENarrativeEndReason::Cancelled && Diagnostic.IsEmpty()
		? TEXT("The requested Dialogue was cancelled.") : Diagnostic;
	// Continue the Quest graph outside the dialogue multicast, including when playback ends during Begin.
	DialogueContinuation = World->GetTimerManager().SetTimerForNextTick(
		FTimerDelegate::CreateWeakLambda(this, [this, Id = DialoguePlaybackId, Output, ResultDiagnostic]()
		{
			if (Status == EQuestStatus::Active && !bFinishRequested && Id == DialoguePlaybackId)
			{
				DialogueContinuation.Invalidate();
				ResolveDialogue(Output, ResultDiagnostic);
				Pump();
			}
		}));
}

void UQuestInstance::ResolveDialogue(EQuestFlowOutput Output, const FString& Diagnostic)
{
	ReleaseDialogueWait(false);
	const FQuestCompiledNode* Node = FindNode(CurrentNodeId);
	PendingNodeId = Node ? FindTarget(*Node, Output) : FGuid();
	if (Output == EQuestFlowOutput::Failed) { LastDiagnostic = Diagnostic; }
	if (!PendingNodeId.IsValid())
	{
		RequestFinish(EQuestStatus::Failed, EQuestEndReason::RuntimeError,
			Diagnostic.IsEmpty() ? TEXT("Play Dialogue has no result route.") : Diagnostic);
	}
}

void UQuestInstance::ReleaseDialogueWait(bool bStopPlayback)
{
	if (UWorld* World = ExecutionWorld.Get()) { World->GetTimerManager().ClearTimer(DialogueContinuation); }
	if (UDialogueSubsystem* Service = DialogueService.Get())
	{ Service->OnDialogueEnded.RemoveDynamic(this, &UQuestInstance::HandleDialogueEnded); }
	UNarrativeSystemComponent* Narrative = DialogueComponent.Get();
	const FGuid PlaybackId = DialoguePlaybackId;
	DialogueService.Reset();
	DialogueComponent.Reset();
	DialoguePlaybackId.Invalidate();
	if (bStopPlayback && PlaybackId.IsValid() && Narrative && Narrative->GetActivePlaybackId() == PlaybackId)
	{
		Narrative->StopDialogue();
	}
}
