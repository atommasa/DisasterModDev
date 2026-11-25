// Copyright Ironic Studio. All Rights Reserved.

#include "NarrativeSystemComponent.h"

#include "Controllers/RPGAIController.h"
#include "GameFramework/Pawn.h"

FGuid UNarrativeSystemComponent::AddDialogueParticipant(FGuid PlaybackId, AActor* Actor)
{
	if (!IsCurrentSpeakerRequest(PlaybackId) || !IsValid(Actor) || Actor->IsActorBeingDestroyed() || Actor->GetWorld() != GetWorld())
	{
		return FGuid();
	}
	FScopedDialogueOperation Operation(*this);
	const FGuid Handle = FGuid::NewGuid();
	DialogueParticipants.Add(Handle, Actor);
	RefreshParticipantStoryRequests();
	return IsCurrentSpeakerRequest(PlaybackId) && DialogueParticipants.Contains(Handle) ? Handle : FGuid();
}

bool UNarrativeSystemComponent::RemoveDialogueParticipant(FGuid PlaybackId, FGuid ParticipantHandle)
{
	if (!IsCurrentSpeakerRequest(PlaybackId) || !ParticipantHandle.IsValid()) { return false; }
	FScopedDialogueOperation Operation(*this);
	if (DialogueParticipants.Remove(ParticipantHandle) == 0) { return false; }
	RefreshParticipantStoryRequests();
	return true;
}

void UNarrativeSystemComponent::RefreshParticipantStoryRequests()
{
	if (bRefreshingParticipantStoryRequests)
	{
		bParticipantStoryRefreshPending = true;
		return;
	}
	FScopedDialogueOperation Operation(*this);
	TGuardValue<bool> Refreshing(bRefreshingParticipantStoryRequests, true);
	const FGuid PlaybackId = ActivePlayback.PlaybackId;
	do
	{
		bParticipantStoryRefreshPending = false;
		if (!IsCurrentSpeakerRequest(PlaybackId)) { return; }
		TSet<TWeakObjectPtr<AActor>> Actors;
		auto Collect = [this, &Actors](TMap<FGuid, TWeakObjectPtr<AActor>>& Bindings, bool bSpeakers)
		{
			for (auto It = Bindings.CreateIterator(); It; ++It)
			{
				AActor* Actor = It.Value().Get();
				if (!IsValid(Actor) || Actor->IsActorBeingDestroyed() || Actor->GetWorld() != GetWorld())
				{
					// Possession can change before EndPlay; retire dead sources before removing their listeners.
					if (bSpeakers) { SequenceOwnedSpeakers.Remove(It.Key()); }
					It.RemoveCurrent();
				}
				else { Actors.Add(Actor); }
			}
		};
		Collect(SpeakerActors, true);
		Collect(DialogueParticipants, false);
		for (auto It = SequenceParticipantSpeakers.CreateIterator(); It; ++It)
		{
			AActor* Actor = It.Value().Get();
			if (!IsValid(Actor) || Actor->IsActorBeingDestroyed()) { It.RemoveCurrent(); }
		}
		for (auto It = SequenceSpawnedParticipants.CreateIterator(); It; ++It)
		{
			APawn* Pawn = It->Get();
			if (!IsValid(Pawn) || Pawn->IsActorBeingDestroyed() || Pawn->GetWorld() != GetWorld()) { It.RemoveCurrent(); }
			else { Actors.Add(Pawn); }
		}
		for (const auto& Key : ParticipantObservedActors)
		{
			if (!Actors.Contains(Key) && Key.IsValid()) { Key->OnEndPlay.RemoveDynamic(this, &ThisClass::HandleParticipantEndPlay); }
		}
		TSet<TWeakObjectPtr<APawn>> Desired;
		for (const auto& Key : Actors)
		{
			if (!ParticipantObservedActors.Contains(Key)) { Key->OnEndPlay.AddUniqueDynamic(this, &ThisClass::HandleParticipantEndPlay); }
			APawn* Pawn = Cast<APawn>(Key.Get());
			if (!Pawn) { continue; }
			// Option focus is temporary UI state. Retention rules only select already registered participants.
			const bool bRetained = RetainedStoryModeParticipants.ContainsByPredicate([this, Pawn](const FDialogueStoryModeParticipant& Participant)
			{
				if (Participant.Source == EDialogueStoryModeParticipantSource::Speaker)
				{
					AActor* Speaker = GetSpeakerActor(Participant.SpeakerGuid);
					if (!Speaker) { Speaker = SequenceParticipantSpeakers.FindRef(Participant.SpeakerGuid).Get(); }
					return Speaker == Pawn;
				}
				return Participant.Source == EDialogueStoryModeParticipantSource::ParticipantTag && Pawn->ActorHasTag(Participant.ParticipantTag);
			});
			if (InteractionMode == EDialogueInteractionMode::Focused || bRetained) { Desired.Add(Pawn); }
		}
		ParticipantObservedActors = MoveTemp(Actors);

		TArray<TWeakObjectPtr<APawn>> Previous;
		ParticipantStoryRequests.GetKeys(Previous);
		for (const auto& Key : Previous)
		{
			if (Desired.Contains(Key)) { continue; }
			FParticipantStoryRequest Retired;
			ParticipantStoryRequests.RemoveAndCopyValue(Key, Retired);
			if (APawn* Pawn = Key.Get())
			{
				Pawn->ReceiveControllerChangedDelegate.RemoveDynamic(this, &ThisClass::HandleParticipantControllerChanged);
			}
			if (ARPGAIController* Controller = Retired.Controller.Get()) { Controller->SetStoryModeRequest(Retired.RequestId, false); }
			if (!IsCurrentSpeakerRequest(PlaybackId)) { return; }
			if (bParticipantStoryRefreshPending) { break; }
		}
		if (bParticipantStoryRefreshPending) { continue; }

		for (const auto& Key : Desired)
		{
			APawn* Pawn = Key.Get();
			if (!IsValid(Pawn) || Pawn->IsActorBeingDestroyed() || Pawn->GetWorld() != GetWorld())
			{
				bParticipantStoryRefreshPending = true;
				break;
			}
			FParticipantStoryRequest& Request = ParticipantStoryRequests.FindOrAdd(Key);
			if (!Request.RequestId.IsValid())
			{
				Request.RequestId = FGuid::NewGuid();
				Pawn->ReceiveControllerChangedDelegate.AddUniqueDynamic(this, &ThisClass::HandleParticipantControllerChanged);
			}
		}
		if (bParticipantStoryRefreshPending) { continue; }
		TSet<TWeakObjectPtr<ARPGAIController>> Observed;
		for (const auto& Key : Desired)
		{
			auto* Controller = Cast<ARPGAIController>(Key->GetController());
			if (IsValid(Controller) && !Controller->IsActorBeingDestroyed()) { Observed.Add(Controller); }
		}
		for (const auto& Key : ParticipantObservedControllers)
		{
			if (!Observed.Contains(Key) && Key.IsValid())
			{
				Key->OnPossessedPawnChanged.RemoveDynamic(this, &ThisClass::HandleParticipantPossessionChanged);
			}
		}
		for (const auto& Key : Observed)
		{
			if (!ParticipantObservedControllers.Contains(Key))
			{
				// Pawn's controller-change event precedes Controller.SetPawn; this event follows completed possession.
				Key->OnPossessedPawnChanged.AddUniqueDynamic(this, &ThisClass::HandleParticipantPossessionChanged);
			}
		}
		ParticipantObservedControllers = MoveTemp(Observed);
		for (const auto& Key : Desired)
		{
			APawn* Pawn = Key.Get();
			auto* Controller = Pawn ? Cast<ARPGAIController>(Pawn->GetController()) : nullptr;
			if (!IsValid(Controller) || Controller->IsActorBeingDestroyed() || Controller->GetPawn() != Pawn) { Controller = nullptr; }
			FParticipantStoryRequest& Request = ParticipantStoryRequests.FindChecked(Key);
			if (Request.Controller.Get() == Controller) { continue; }
			const FGuid RequestId = Request.RequestId;
			const TWeakObjectPtr<ARPGAIController> NextController(Controller);
			const auto PreviousController = Request.Controller;
			Request.Controller.Reset();
			if (ARPGAIController* Old = PreviousController.Get()) { Old->SetStoryModeRequest(RequestId, false); }
			if (!IsCurrentSpeakerRequest(PlaybackId)) { return; }
			if (bParticipantStoryRefreshPending) { break; }
			Controller = NextController.Get();
			if (Controller && (Controller->IsActorBeingDestroyed() || Controller->GetPawn() != Pawn)) { Controller = nullptr; }
			if (Controller)
			{
				// Install ownership before the notification, which may stop playback or replace this binding.
				Request.Controller = Controller;
				const bool bAccepted = Controller->SetStoryModeRequest(RequestId, true);
				if (!IsCurrentSpeakerRequest(PlaybackId)) { return; }
				if (!bAccepted) { ParticipantStoryRequests.FindChecked(Key).Controller.Reset(); }
				if (bParticipantStoryRefreshPending) { break; }
			}
		}
	} while (bParticipantStoryRefreshPending);
}

void UNarrativeSystemComponent::ReleaseParticipantStoryRequests()
{
	// Clear source registrations before release notifications can reenter this component.
	DialogueParticipants.Reset();
	RetainedStoryModeParticipants.Reset();
	SequenceParticipantSpeakers.Reset();
	SequenceSpawnedParticipants.Reset();
	const auto Retired = MoveTemp(ParticipantStoryRequests);
	const auto Actors = MoveTemp(ParticipantObservedActors);
	const auto Observed = MoveTemp(ParticipantObservedControllers);
	for (const auto& Key : Actors)
	{
		if (Key.IsValid()) { Key->OnEndPlay.RemoveDynamic(this, &ThisClass::HandleParticipantEndPlay); }
	}
	for (const auto& Key : Observed)
	{
		if (Key.IsValid()) { Key->OnPossessedPawnChanged.RemoveDynamic(this, &ThisClass::HandleParticipantPossessionChanged); }
	}
	for (const auto& Pair : Retired)
	{
		if (APawn* Pawn = Pair.Key.Get())
		{
			Pawn->ReceiveControllerChangedDelegate.RemoveDynamic(this, &ThisClass::HandleParticipantControllerChanged);
		}
	}
	for (const auto& Pair : Retired)
	{
		if (ARPGAIController* Controller = Pair.Value.Controller.Get()) { Controller->SetStoryModeRequest(Pair.Value.RequestId, false); }
	}
}

void UNarrativeSystemComponent::HandleParticipantControllerChanged(APawn*, AController*, AController*)
{
	RefreshParticipantStoryRequests();
}

void UNarrativeSystemComponent::HandleParticipantPossessionChanged(APawn*, APawn*)
{
	RefreshParticipantStoryRequests();
}

void UNarrativeSystemComponent::HandleParticipantEndPlay(AActor* Actor, EEndPlayReason::Type)
{
	if (auto* Pawn = Cast<APawn>(Actor)) { SequenceSpawnedParticipants.Remove(Pawn); }
	for (auto It = DialogueParticipants.CreateIterator(); It; ++It)
	{
		if (It.Value().Get() == Actor) { It.RemoveCurrent(); }
	}
	for (auto It = SpeakerActors.CreateIterator(); It; ++It)
	{
		if (It.Value().Get() == Actor) { SequenceOwnedSpeakers.Remove(It.Key()); It.RemoveCurrent(); }
	}
	RefreshParticipantStoryRequests();
}
