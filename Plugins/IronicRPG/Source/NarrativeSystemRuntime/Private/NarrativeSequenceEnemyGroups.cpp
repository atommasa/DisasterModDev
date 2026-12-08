// Copyright Ironic Studio. All Rights Reserved.
#include "NarrativeSystemComponent.h"
#include "Characters/EnemyGroup.h"
#include "Narrative/Sequence/NarrativeSequenceSpeakers.h"
#include "Evaluation/MovieSceneEvaluationState.h"
#include "LevelSequencePlayer.h"
#include "MovieSceneSpawnRegister.h"
#include "UObject/StrongObjectPtr.h"

bool UNarrativeCutsceneNodeInfo::ValidateEnemyGroupBindings(FString& Diagnostic) const
{
	Diagnostic.Reset();
	for (int32 Index = 0; Index < EnemyGroupBindings.Num(); ++Index)
	{
		const auto& Binding = EnemyGroupBindings[Index];
		if (Binding.EnemyGroupReference.IsNull() || !UNarrativeSequenceSpeakers::IsSpawnable(Cutscene, Binding.BindingId))
		{ Diagnostic = TEXT("Enemy Group bindings require an Enemy Group Reference and a native root Spawnable from the selected LS."); return false; }
		for (int32 Previous = 0; Previous < Index; ++Previous)
		{
			if (EnemyGroupBindings[Previous].EnemyGroupReference == Binding.EnemyGroupReference && EnemyGroupBindings[Previous].BindingId == Binding.BindingId)
			{ Diagnostic = TEXT("An Enemy Group cannot reserve the same Spawnable twice."); return false; }
		}
	}
	return true;
}

bool UNarrativeSystemComponent::PrepareSequenceEnemyGroups(const UNarrativeCutsceneNodeInfo& Info, FString& Diagnostic)
{
	if (!Info.ValidateEnemyGroupBindings(Diagnostic)) { return false; }
	const FGuid Playback = GetActivePlaybackId();
	const uint64 Request = SequenceRequest;
	struct FPlan { TWeakObjectPtr<AEnemyGroup> Group; FGuid Binding; bool bComplete; };
	TArray<FPlan> Plan;
	TSet<FGuid> SuppressedBindings;
	for (const auto& Binding : Info.EnemyGroupBindings)
	{
		AEnemyGroup* Group = AEnemyGroup::ResolveReference(Binding.EnemyGroupReference, GetWorld());
		if (!Group || Group->GetWorld() != GetWorld() || !UNarrativeSequenceSpeakers::IsSpawnable(Info.Cutscene, Binding.BindingId))
		{ Diagnostic = TEXT("Enemy Group bindings require a bound same-world group and a native root Spawnable."); return false; }
		if (Plan.ContainsByPredicate([&](const FPlan& Item) { return Item.Group.Get() == Group && Item.Binding == Binding.BindingId; }))
		{ Diagnostic = TEXT("An Enemy Group cannot reserve the same Spawnable twice in one Play Sequence node."); return false; }
		const auto Progress = Group->GetGroupProgress();
		if (!IsCurrentSpeakerRequest(Playback) || Request != SequenceRequest) { return false; }
		if (Progress.bCleared)
		{
			SuppressedBindings.Add(Binding.BindingId);
			continue;
		}
		if (Progress.bRegistrationComplete || Progress.bUnavailable)
		{ Diagnostic = TEXT("The bound Enemy Group must allow future enemies and have open registration."); return false; }
		Plan.Add({ Group, Binding.BindingId, Binding.bCompleteRegistration });
	}
	if (Plan.ContainsByPredicate([&](const FPlan& Item) { return SuppressedBindings.Contains(Item.Binding); }))
	{
		Diagnostic = TEXT("A Sequence Spawnable is shared by a cleared group and a group still expecting enemies.");
		return false;
	}
	if (!SuppressedBindings.IsEmpty())
	{
		using namespace UE::MovieScene;
		const auto PlaybackState = SequencePlayer ? SequencePlayer->GetEvaluationTemplate().GetSharedPlaybackState() : nullptr;
		if (!PlaybackState)
		{
			Diagnostic = TEXT("Could not suppress cleared Enemy Group Spawnables before playback.");
			return false;
		}
		auto* Overrides = PlaybackState->FindCapability<IStaticBindingOverridesPlaybackCapability>();
		if (!Overrides) { Overrides = &PlaybackState->AddCapability<FStaticBindingOverrides>(); }
		// Redirect to an unbound operand so the spawn track skips this binding for the entire playback.
		const FMovieSceneEvaluationOperand NoBinding(MovieSceneSequenceID::Invalid, FGuid());
		for (const FGuid& Binding : SuppressedBindings) { Overrides->AddBindingOverride({ MovieSceneSequenceID::Root, Binding }, NoBinding); }
	}
	TSet<TWeakObjectPtr<AEnemyGroup>> Complete;
	for (const auto& Item : Plan)
	{
		TStrongObjectPtr<AEnemyGroup> Group(Item.Group.Get());
		if (!Group.IsValid()) { Diagnostic = TEXT("The Enemy Group disappeared while reserving LS enemies."); return false; }
		const FGuid Ticket = Group->ReserveEnemy();
		if (!IsCurrentSpeakerRequest(Playback) || Request != SequenceRequest)
		{ Group->FailEnemyReservation(Ticket); return false; }
		if (!Ticket.IsValid()) { Diagnostic = Group->GetLastDiagnostic(); return false; }
		SequenceEnemyReservations.Add({ Group.Get(), Item.Binding, Ticket });
		if (Item.bComplete) { Complete.Add(Group.Get()); }
	}
	for (const auto& Weak : Complete)
	{
		if (auto* Group = Weak.Get()) { Group->CompleteEnemyRegistration(); }
		if (!IsCurrentSpeakerRequest(Playback) || Request != SequenceRequest) { return false; }
	}
	return true;
}

void UNarrativeSystemComponent::RefreshSequenceEnemyGroups(ULevelSequencePlayer& Source)
{
	if (&Source != SequencePlayer || !IsDialogueActive() || bFinishing || bEndingPlay) { return; }
	const auto PlaybackState = Source.GetEvaluationTemplate().GetSharedPlaybackState();
	const auto* Register = PlaybackState ? PlaybackState->FindCapability<FMovieSceneSpawnRegister>() : nullptr;
	if (!Register) { return; }
	const auto Reservations = SequenceEnemyReservations;
	const FGuid Playback = GetActivePlaybackId();
	for (const auto& Item : Reservations)
	{
		if (!IsCurrentSpeakerRequest(Playback) || &Source != SequencePlayer) { return; }
		TStrongObjectPtr<AEnemyGroup> Group(Item.Group.Get());
		if (!Group.IsValid()) { Finish(ENarrativeEndReason::Failed, TEXT("The Sequence Enemy Group disappeared.")); return; }
		if (Group->IsEncounterCleared()) { continue; }
		auto* Enemy = Cast<AActor>(Register->FindSpawnedObject(Item.Binding, MovieSceneSequenceID::Root, 0).Get());
		if (!IsValid(Enemy) || Enemy->IsActorBeingDestroyed()) { continue; }
		if (!Group->RegisterEnemy(Enemy, Item.Reservation).IsValid())
		{
			if (IsCurrentSpeakerRequest(Playback)) { Finish(ENarrativeEndReason::Failed, Group->GetLastDiagnostic()); }
			return;
		}
	}
}

void UNarrativeSystemComponent::ReleaseSequenceEnemyGroups()
{
	const auto Reservations = MoveTemp(SequenceEnemyReservations);
	for (const auto& Item : Reservations)
	{
		if (auto* Group = Item.Group.Get()) { Group->FailEnemyReservation(Item.Reservation); }
	}
}
