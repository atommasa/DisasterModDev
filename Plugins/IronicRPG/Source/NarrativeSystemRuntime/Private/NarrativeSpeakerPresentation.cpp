// Copyright Ironic Studio. All Rights Reserved.
#include "NarrativeSystemComponent.h"

#include "BrainComponent.h"
#include "Controllers/RPGAIController.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Narrative/Dialogue.h"

bool UNarrativeSystemComponent::IsCurrentSpeakerRequest(FGuid PlaybackId) const
{
	return PlaybackId.IsValid() && PlaybackId == ActivePlayback.PlaybackId && IsDialogueActive() && !bFinishing && !bEndingPlay;
}

bool UNarrativeSystemComponent::BindSpeakerActor(FGuid PlaybackId, FGuid SpeakerGuid, AActor* Actor)
{
	if (!IsCurrentSpeakerRequest(PlaybackId) || bUpdatingSpeakerStage || !SpeakerGuid.IsValid() || !ActiveDialogue ||
		(Actor && (!IsValid(Actor) || Actor->IsActorBeingDestroyed() || Actor->GetWorld() != GetWorld())))
	{
		return false;
	}
	if (!ActiveDialogue->Speakers.ContainsByPredicate([SpeakerGuid](const FSpeakerData& Speaker) { return Speaker.SpeakerGuid == SpeakerGuid; }))
	{
		return false;
	}
	FScopedDialogueOperation Operation(*this);
	if (const FStagedSpeaker* Stage = StagedSpeakers.Find(SpeakerGuid))
	{
		return Actor && Stage->Actor.Get() == Actor;
	}
	SequenceOwnedSpeakers.Remove(SpeakerGuid);
	SequenceParticipantSpeakers.Remove(SpeakerGuid);
	if (Actor) { SpeakerActors.Add(SpeakerGuid, Actor); }
	else { SpeakerActors.Remove(SpeakerGuid); }
	RefreshParticipantStoryRequests();
	return IsCurrentSpeakerRequest(PlaybackId);
}

bool UNarrativeSystemComponent::SetSpeakerStaged(FGuid PlaybackId, FGuid SpeakerGuid, bool bStaged)
{
	if (!IsCurrentSpeakerRequest(PlaybackId) || bUpdatingSpeakerStage || !SpeakerGuid.IsValid()) { return false; }
	FScopedDialogueOperation Operation(*this);
	TGuardValue<bool> Updating(bUpdatingSpeakerStage, true);
	if (!bStaged)
	{
		if (!StagedSpeakers.Contains(SpeakerGuid)) { return GetSpeakerActor(SpeakerGuid) != nullptr; }
		RestoreStagedSpeaker(SpeakerGuid);
		return IsCurrentSpeakerRequest(PlaybackId);
	}
	if (const FStagedSpeaker* Existing = StagedSpeakers.Find(SpeakerGuid)) { return Existing->Actor.IsValid(); }

	AActor* Actor = GetSpeakerActor(SpeakerGuid);
	APawn* Pawn = Cast<APawn>(Actor);
	if (!Actor || (Pawn && Pawn->IsPlayerControlled())) { return false; }
	for (const auto& Pair : StagedSpeakers)
	{
		if (Pair.Value.Actor.Get() == Actor) { return false; }
	}

	TStrongObjectPtr<AActor> KeepActorAlive(Actor);
	FStagedSpeaker& Stage = StagedSpeakers.Add(SpeakerGuid);
	Stage.Actor = Actor;
	Stage.bWasHidden = Actor->IsHidden();
	Stage.bHadCollision = Actor->GetActorEnableCollision();
	if (Pawn) { Pawn->ReceiveControllerChangedDelegate.AddUniqueDynamic(this, &ThisClass::HandleStagedPawnControllerChanged); }
	const auto IsStillStaged = [this, PlaybackId, SpeakerGuid, Actor]()
	{
		return IsCurrentSpeakerRequest(PlaybackId) && StagedSpeakers.Contains(SpeakerGuid) && IsValid(Actor) && !Actor->IsActorBeingDestroyed();
	};
	AAIController* AI = Pawn ? Cast<AAIController>(Pawn->GetController()) : nullptr;
	const TWeakObjectPtr<AAIController> WeakAI(AI);
	UBrainComponent* Brain = AI ? AI->GetBrainComponent() : nullptr;
	if (IsValid(Brain) && Brain->IsRunning() && !Brain->IsPaused())
	{
		Stage.PausedBrain = Brain;
		Brain->PauseLogic(TEXT("Dialogue speaker is staged"));
	}
	if (!IsStillStaged()) { return false; }
	if (const ACharacter* Character = Cast<ACharacter>(Actor))
	{
		UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
		if (Movement && Movement->MovementMode != MOVE_None)
		{
			Stage.DisabledMovement = Movement;
			Stage.PreviousMovementMode = Movement->MovementMode;
			Stage.PreviousCustomMovementMode = Movement->CustomMovementMode;
			const TWeakObjectPtr<UCharacterMovementComponent> WeakMovement(Movement);
			Movement->StopMovementImmediately();
			if (!IsStillStaged() || !WeakMovement.IsValid()) { return false; }
			WeakMovement->DisableMovement();
		}
	}
	if (!IsStillStaged()) { return false; }
	Actor->SetActorHiddenInGame(true);
	if (!IsStillStaged()) { return false; }
	Actor->SetActorEnableCollision(false);
	if (AAIController* CurrentAI = WeakAI.Get(); IsStillStaged() && CurrentAI && CurrentAI->GetPawn() == Pawn)
	{
		CurrentAI->StopMovement();
	}
	return IsStillStaged();
}

void UNarrativeSystemComponent::RestoreStagedSpeaker(FGuid SpeakerGuid)
{
	FStagedSpeaker Stage;
	if (!StagedSpeakers.RemoveAndCopyValue(SpeakerGuid, Stage)) { return; }
	AActor* Actor = Stage.Actor.Get();
	if (!Actor || Actor->IsActorBeingDestroyed()) { return; }
	TStrongObjectPtr<AActor> KeepActorAlive(Actor);
	APawn* Pawn = Cast<APawn>(Actor);
	if (Pawn) { Pawn->ReceiveControllerChangedDelegate.RemoveDynamic(this, &ThisClass::HandleStagedPawnControllerChanged); }
	Actor->SetActorHiddenInGame(Stage.bWasHidden);
	if (IsValid(Actor) && !Actor->IsActorBeingDestroyed()) { Actor->SetActorEnableCollision(Stage.bHadCollision); }
	if (UCharacterMovementComponent* Movement = Stage.DisabledMovement.Get(); Movement && Movement->MovementMode == MOVE_None &&
		IsValid(Actor) && !Actor->IsActorBeingDestroyed())
	{
		Movement->SetMovementMode(static_cast<EMovementMode>(Stage.PreviousMovementMode), Stage.PreviousCustomMovementMode);
	}
	UBrainComponent* Brain = Stage.PausedBrain.Get();
	if (Brain && Brain->IsPaused() && IsValid(Pawn) && Brain->GetAIOwner() && Pawn->GetController() == Brain->GetAIOwner() &&
		Brain->GetAIOwner()->GetPawn() == Pawn)
	{
		Brain->ResumeLogic(TEXT("Dialogue speaker has left staging"));
	}
}

void UNarrativeSystemComponent::HandleStagedPawnControllerChanged(APawn* Pawn, AController*, AController* NewController)
{
	if (!NewController || !NewController->IsPlayerController()) { return; }
	for (const auto& Pair : StagedSpeakers)
	{
		if (Pair.Value.Actor.Get() == Pawn)
		{
			FScopedDialogueOperation Operation(*this);
			TGuardValue<bool> Updating(bUpdatingSpeakerStage, true);
			const FGuid SpeakerGuid = Pair.Key;
			RestoreStagedSpeaker(SpeakerGuid);
			return;
		}
	}
}

bool UNarrativeSystemComponent::SetActorStoryMode(FGuid PlaybackId, AActor* Actor, bool bRequested)
{
	if (!IsCurrentSpeakerRequest(PlaybackId) || !IsValid(Actor) || Actor->IsActorBeingDestroyed() || Actor->GetWorld() != GetWorld())
	{
		return false;
	}
	FScopedDialogueOperation Operation(*this);
	const TWeakObjectPtr<AActor> Key(Actor);
	const auto Previous = StoryControllers.FindRef(Key);
	if (!bRequested)
	{
		StoryControllers.Remove(Key);
		ARPGAIController* Controller = Previous.Get();
		return Controller && Controller->SetStoryModeRequest(PlaybackId, false);
	}

	const APawn* Pawn = Cast<APawn>(Actor);
	ARPGAIController* Controller = Pawn ? Cast<ARPGAIController>(Pawn->GetController()) : nullptr;
	if (!IsValid(Controller) || Controller->GetPawn() != Pawn) { return false; }
	const TWeakObjectPtr<ARPGAIController> WeakController(Controller);
	if (ARPGAIController* OldController = Previous.Get(); OldController && OldController != Controller)
	{
		StoryControllers.Remove(Key);
		OldController->SetStoryModeRequest(PlaybackId, false);
		if (!IsCurrentSpeakerRequest(PlaybackId) || !WeakController.IsValid() || WeakController->GetPawn() != Pawn) { return false; }
	}
	// Register ownership before notifying Blueprint, which can synchronously stop the dialogue.
	StoryControllers.Add(Key, Controller);
	if (!Controller->SetStoryModeRequest(PlaybackId, true))
	{
		StoryControllers.Remove(Key);
		return false;
	}
	return IsCurrentSpeakerRequest(PlaybackId) && WeakController.IsValid() && WeakController->GetPawn() == Pawn;
}

void UNarrativeSystemComponent::ReleaseSpeakerPresentation(FGuid PlaybackId)
{
	// Release story requests before resuming staged brains, so they re-evaluate current facts on resume.
	ReleaseParticipantStoryRequests();
	for (const auto& Pair : StoryControllers)
	{
		if (ARPGAIController* Controller = Pair.Value.Get()) { Controller->SetStoryModeRequest(PlaybackId, false); }
	}
	StoryControllers.Reset();
	TArray<FGuid> Staged;
	StagedSpeakers.GetKeys(Staged);
	for (const FGuid& SpeakerGuid : Staged) { RestoreStagedSpeaker(SpeakerGuid); }
}
