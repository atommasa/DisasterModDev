// Copyright Ironic Studio. All Rights Reserved.

#include "Narrative/Sequence/NarrativeSequenceSpeakers.h"

#include "Bindings/MovieSceneSpawnableActorBinding.h"
#include "Bindings/MovieSceneReplaceableActorBinding.h"
#include "LevelSequence.h"
#include "MovieScene.h"
#include "MovieSceneBindingReferences.h"
#include "Narrative/Sequence/MovieSceneDialogueSubtitleTrack.h"

const UNarrativeSequenceSpeakers* UNarrativeSequenceSpeakers::Find(const ULevelSequence* Sequence)
{
	const auto* UserData = Sequence ? Sequence->GetAssetUserDataArray() : nullptr;
	if (UserData)
	{
		for (const UAssetUserData* Entry : *UserData)
		{
			if (const auto* Table = Cast<UNarrativeSequenceSpeakers>(Entry)) { return Table; }
		}
	}
	return nullptr;
}

bool UNarrativeSequenceSpeakers::IsSpawnable(const ULevelSequence* Sequence, FGuid Binding)
{
	UMovieScene* Scene = Sequence ? Sequence->GetMovieScene() : nullptr;
	if (!Scene || !Binding.IsValid()) { return false; }
	if (Scene->FindSpawnable(Binding)) { return true; }
	const FMovieSceneBindingReferences* References = Sequence->GetBindingReferences();
	return References && References->GetReferences(Binding).Num() == 1 &&
		Cast<UMovieSceneSpawnableActorBinding>(References->GetCustomBinding(Binding, 0));
}

bool UNarrativeSequenceSpeakers::IsReplaceable(const ULevelSequence* Sequence, FGuid Binding)
{
	const FMovieSceneBindingReferences* References = Sequence && Binding.IsValid() ? Sequence->GetBindingReferences() : nullptr;
	return References && References->GetReferences(Binding).Num() == 1 &&
		Cast<UMovieSceneReplaceableActorBinding>(References->GetCustomBinding(Binding, 0));
}

TSet<FName> UNarrativeSequenceSpeakers::GetSubtitleIds(const ULevelSequence* Sequence)
{
	TSet<FName> Ids;
	const UMovieScene* Scene = Sequence ? Sequence->GetMovieScene() : nullptr;
	const auto* Track = Scene ? Scene->FindTrack<UMovieSceneDialogueSubtitleTrack>() : nullptr;
	if (Track)
	{
		for (const UMovieSceneSection* Section : Track->GetAllSections())
		{
			const auto* Clip = Cast<UMovieSceneDialogueSubtitleSection>(Section);
			if (Clip && !Clip->Subtitle.SequenceSpeakerId.IsNone()) { Ids.Add(Clip->Subtitle.SequenceSpeakerId); }
		}
	}
	return Ids;
}

#if WITH_EDITOR
TMap<FName, FGuid> UNarrativeSequenceSpeakers::GetEditableBindings(const ULevelSequence& Sequence)
{
	if (const auto* Data = Find(&Sequence)) { return Data->Bindings; }
	TMap<FName, FGuid> Bindings;
	if (const UMovieScene* Scene = Sequence.GetMovieScene())
	{
		for (const auto& [Tag, Tagged] : Scene->AllTaggedBindings())
		{
			const FString Name = Tag.ToString();
			if (!Name.StartsWith(TEXT("Speaker.")) || Name.Len() <= 8 || Tagged.IDs.Num() != 1) { continue; }
			const auto& Binding = Tagged.IDs[0];
			if (Binding.IsFixedBinding() && Binding.GetRelativeSequenceID() == MovieSceneSequenceID::Root &&
				(IsSpawnable(&Sequence, Binding.GetGuid()) || IsReplaceable(&Sequence, Binding.GetGuid())))
			{
				const FName Id(*Name.RightChop(8));
				if (!Id.IsNone()) { Bindings.Add(Id, Binding.GetGuid()); }
			}
		}
	}
	return Bindings;
}

UNarrativeSequenceSpeakers* UNarrativeSequenceSpeakers::FindOrCreate(ULevelSequence& Sequence)
{
	if (auto* Existing = Cast<UNarrativeSequenceSpeakers>(Sequence.GetAssetUserDataOfClass(StaticClass()))) { return Existing; }
	Sequence.Modify();
	auto* Data = NewObject<UNarrativeSequenceSpeakers>(&Sequence, NAME_None, RF_Transactional);
	// Existing assets keep their native tags, but the table takes over once an author edits an ID.
	Data->Bindings = GetEditableBindings(Sequence);
	Sequence.AddAssetUserData(Data);
	return Data;
}
#endif
