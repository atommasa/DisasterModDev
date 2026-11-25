// Copyright Ironic Studio. All Rights Reserved.

#include "NarrativeSystemComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Narrative/Dialogue.h"
#include "Narrative/DialogueQuestAcceptor.h"
#include "NarrativeRuntimeGraph.h"
#include "Nodes/NarrativeGrantQuestNodeInfo.h"
#include "UObject/StrongObjectPtr.h"

void UNarrativeSystemComponent::StartQuestGrant(const UNarrativeGrantQuestNodeInfo& Info)
{
	State = ENarrativePlaybackState::WaitingForQuestAcceptance;
	const uint64 Request = Generation;
	auto* Player = Cast<APlayerController>(GetOwner());
	auto* Game = GetWorld() ? GetWorld()->GetGameInstance() : nullptr;
	if (!IsValid(Player) || !Game)
	{
		ResolveQuestGrant(false, TEXT("Grant Quest requires a player controller in a game instance."), Request);
		return;
	}

	UGameInstanceSubsystem* Acceptor = nullptr;
	Game->ForEachSubsystem<UGameInstanceSubsystem>([&Acceptor](UGameInstanceSubsystem* Subsystem)
	{
		if (!Acceptor && Cast<IDialogueQuestAcceptor>(Subsystem)) { Acceptor = Subsystem; }
	});
	TStrongObjectPtr<UGameInstanceSubsystem> AcceptorAlive(Acceptor);
	if (!AcceptorAlive.IsValid())
	{
		ResolveQuestGrant(false, TEXT("Grant Quest could not find a quest acceptance service."), Request);
		return;
	}

	TStrongObjectPtr<UNarrativeSystemComponent> Self(this);
	FSimpleDelegate Cancel = CastChecked<IDialogueQuestAcceptor>(Acceptor)->RequestDialogueQuestFromSource(
		Info.QuestId, Player, GetDialogueSource(),
		FDialogueQuestAcceptance::CreateUObject(this, &UNarrativeSystemComponent::ResolveQuestGrant, Request));
	if (Generation == Request && State == ENarrativePlaybackState::WaitingForQuestAcceptance)
	{
		CancelQuestGrant = MoveTemp(Cancel);
	}
	else
	{
		Cancel.ExecuteIfBound();
	}
}

void UNarrativeSystemComponent::ResolveQuestGrant(bool bAccepted, const FString& Diagnostic, uint64 Request)
{
	FScopedDialogueOperation Operation(*this);
	if (Generation != Request || State != ENarrativePlaybackState::WaitingForQuestAcceptance || bFinishing || bEndingPlay) { return; }
	TStrongObjectPtr<UNarrativeSystemComponent> Self(this);
	TStrongObjectPtr<UNarrativeRuntimeGraph> Graph(ActiveGraph);
	TStrongObjectPtr<UDialogue> Dialogue(ActiveDialogue);
	CancelQuestGrant.Unbind();
	if (!bAccepted)
	{
		if (!CurrentNode->OutputPins[1]->Connection)
		{
			Finish(ENarrativeEndReason::Failed, Diagnostic);
			return;
		}
		LastDiagnostic = Diagnostic;
	}
	{
		TGuardValue<bool> Guard(bPumping, true);
		FollowOutput(bAccepted ? 0 : 1);
	}
	Pump();
}

void UNarrativeSystemComponent::ReleaseQuestGrant()
{
	FSimpleDelegate Cancel = MoveTemp(CancelQuestGrant);
	Cancel.ExecuteIfBound();
}
