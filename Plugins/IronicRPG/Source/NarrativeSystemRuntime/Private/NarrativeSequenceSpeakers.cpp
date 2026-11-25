// Copyright Ironic Studio. All Rights Reserved.
#include "Narrative/Sequence/NarrativeSequenceSpeakers.h"

#include "NarrativeSystemComponent.h"

#include "LevelSequenceActor.h"
#include "LevelSequencePlayer.h"
#include "MovieScene.h"
#include "MovieSceneBindingReferences.h"
#include "MovieSceneSpawnRegister.h"
#include "Evaluation/MovieSceneSequenceHierarchy.h"
#include "GameFramework/Pawn.h"
#include "Characters/Components/CombatComponent.h"

bool UNarrativeSystemComponent::BindReplaceableSequenceSpeakers(
	ALevelSequenceActor& Actor, const TArray<FDialogueSequenceSpeakerBinding>& Plan, FString& Diagnostic)
{
	TArray<TPair<const FDialogueSequenceSpeakerBinding*, AActor*>> Replacements;
	TSet<AActor*> UsedActors;
	for (const auto& Binding : Plan)
	{
		if (!Binding.bReplaceable) { continue; }
		AActor* Resolved = GetSpeakerActor(Binding.SpeakerGuid);
		const auto* Combat = IsValid(Resolved) ? Resolved->FindComponentByClass<UCombatComponent>() : nullptr;
		if (Combat && Combat->IsCharacterDead())
		{ Diagnostic = TEXT("A Replaceable speaker cannot use a defeated character."); return false; }
		if (!IsValid(Resolved) || Resolved->IsActorBeingDestroyed() || Resolved->GetWorld() != GetWorld())
		{
			Diagnostic = FString::Printf(TEXT("Sequence Speaker ID '%s' requires its Dialogue Speaker to have a bound Actor."), *Binding.Id.ToString());
			return false;
		}
		if (UsedActors.Contains(Resolved) || StagedSpeakers.Contains(Binding.SpeakerGuid))
		{
			Diagnostic = FString::Printf(TEXT("Sequence Speaker ID '%s' resolves to a repeated Actor or a staged Speaker."), *Binding.Id.ToString());
			return false;
		}
		UsedActors.Add(Resolved);
		Replacements.Emplace(&Binding, Resolved);
	}

	// Set every override before the initial seek can evaluate camera, animation, or subtitles.
	for (const auto& [Binding, Resolved] : Replacements)
	{
		Actor.SetBinding(Binding->ObjectBinding, { Resolved }, false);
	}
	return true;
}

void UNarrativeSystemComponent::RefreshSequenceEvaluation(
	const UMovieSceneSequencePlayer& Source, FFrameTime CurrentTime, FFrameTime PreviousTime)
{
	if (&Source != SequencePlayer || !IsDialogueActive() || bFinishing || bEndingPlay) { return; }
	CaptureSequenceExitCamera(*SequencePlayer);
	RefreshSequenceSpeakers(*SequencePlayer);
	if (&Source != SequencePlayer) { return; }
	RefreshSequenceEnemyGroups(*SequencePlayer);
	if (&Source != SequencePlayer) { return; }
	RefreshSubtitleSections(Source, CurrentTime, PreviousTime);
	if (&Source == SequencePlayer) { ReleaseLoadingPresentation(); }
}

void UNarrativeSystemComponent::RefreshSequenceSpeakers(ULevelSequencePlayer& Source)
{
	const FGuid PlaybackId = ActivePlayback.PlaybackId;
	if (!IsCurrentSpeakerRequest(PlaybackId) || &Source != SequencePlayer) { return; }
	const auto PlaybackState = Source.GetEvaluationTemplate().GetSharedPlaybackState();
	const auto* SpawnRegister = PlaybackState ? PlaybackState->FindCapability<FMovieSceneSpawnRegister>() : nullptr;
	TArray<FMovieSceneSequenceID> SequenceIDs;
	if (const auto* Hierarchy = Source.GetEvaluationTemplate().GetHierarchy()) { Hierarchy->AllSubSequenceIDs(SequenceIDs); }
	SequenceIDs.Add(MovieSceneSequenceID::Root);
	for (const FMovieSceneSequenceID SequenceID : SequenceIDs)
	{
		const auto* Sequence = Source.GetEvaluationTemplate().GetSequence(SequenceID);
		const UMovieScene* Scene = Sequence ? Sequence->GetMovieScene() : nullptr;
		if (!Scene || !SpawnRegister) { continue; }
		const FMovieSceneBindingReferences* References = Sequence->GetBindingReferences();
		for (const FMovieSceneBinding& Binding : Scene->GetBindings())
		{
			const int32 Count = References ? FMath::Max(1, References->GetReferences(Binding.GetObjectGuid()).Num()) : 1;
			for (int32 Index = 0; Index < Count; ++Index)
			{
				// Read only the native spawn register: resolving a binding here could spawn it before its authored time.
				auto* Pawn = Cast<APawn>(SpawnRegister->FindSpawnedObject(Binding.GetObjectGuid(), SequenceID, Index).Get());
				if (IsValid(Pawn) && !Pawn->IsActorBeingDestroyed() && Pawn->GetWorld() == GetWorld()) { SequenceSpawnedParticipants.Add(Pawn); }
			}
		}
	}
	const auto Plan = SequenceSpeakerPlan;
	for (const FDialogueSequenceSpeakerBinding& Binding : Plan)
	{
		if (!IsCurrentSpeakerRequest(PlaybackId) || &Source != SequencePlayer) { return; }
		if (Binding.bReplaceable || !Binding.ObjectBinding.IsValid()) { continue; }
		const TArray<UObject*> Objects = Source.GetBoundObjects(Binding.ObjectBinding);
		AActor* Resolved = Objects.Num() == 1 ? Cast<AActor>(Objects[0]) : nullptr;
		if (!IsValid(Resolved) || Resolved->IsActorBeingDestroyed() || Resolved->GetWorld() != GetWorld()) { Resolved = nullptr; }

		const FGuid Speaker = Binding.SpeakerGuid;
		if (const auto* Previous = SequenceOwnedSpeakers.Find(Speaker))
		{
			if (Resolved && Previous->Get() == Resolved) { continue; }
			if (const auto* Current = SpeakerActors.Find(Speaker); Current && *Current == *Previous)
			{
				SpeakerActors.Remove(Speaker);
			}
			SequenceOwnedSpeakers.Remove(Speaker);
		}

		// A binding installed by the Trigger or by Blueprint takes precedence over the Sequence.
		if (Resolved && !GetSpeakerActor(Speaker) && BindSpeakerActor(PlaybackId, Speaker, Resolved))
		{
			if (!IsCurrentSpeakerRequest(PlaybackId) || &Source != SequencePlayer) { return; }
			SequenceOwnedSpeakers.Add(Speaker, Resolved);
			SequenceParticipantSpeakers.Add(Speaker, Resolved);
		}
	}
	RefreshParticipantStoryRequests();
}

void UNarrativeSystemComponent::ReleaseSequenceSpeakers()
{
	for (const auto& Pair : SequenceOwnedSpeakers)
	{
		if (const auto* Current = SpeakerActors.Find(Pair.Key); Current && *Current == Pair.Value)
		{
			SpeakerActors.Remove(Pair.Key);
		}
	}
	SequenceOwnedSpeakers.Reset();
	SequenceSpeakerPlan.Reset();
	RefreshParticipantStoryRequests();
}
