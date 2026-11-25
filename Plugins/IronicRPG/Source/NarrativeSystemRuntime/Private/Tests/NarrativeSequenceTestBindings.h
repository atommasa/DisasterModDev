// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "Bindings/MovieSceneReplaceableActorBinding.h"
#include "LevelSequence.h"
#include "MovieScene.h"
#include "MovieSceneBindingReferences.h"
#include "Narrative/Sequence/NarrativeSequenceSpeakers.h"

namespace NarrativeSequenceTestBindings
{
	inline FGuid AddReplaceable(ULevelSequence& Sequence, AActor& Preview, FName Id)
	{
		auto* Scene = Sequence.GetMovieScene();
		auto* Custom = GetMutableDefault<UMovieSceneReplaceableActorBinding>()->CreateNewCustomBinding(&Preview, *Scene);
		if (!Custom) { return {}; }
		const FGuid Binding = Scene->AddPossessable(Id.ToString(), Preview.GetClass());
		static_cast<UMovieSceneSequence&>(Sequence).GetBindingReferences()->AddOrReplaceBinding(Binding, Custom, 0);
		UNarrativeSequenceSpeakers::FindOrCreate(Sequence)->Bindings.Add(Id, Binding);
		return Binding;
	}
}
