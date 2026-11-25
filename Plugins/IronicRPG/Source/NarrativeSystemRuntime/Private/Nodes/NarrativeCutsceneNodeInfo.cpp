// Copyright Ironic Studio. All Rights Reserved.

#include "Nodes/NarrativeCutsceneNodeInfo.h"

#include "Algo/AnyOf.h"
#include "LevelSequence.h"
#include "MovieScene.h"
#include "Narrative/Dialogue.h"
#include "Narrative/Sequence/NarrativeSequenceSpeakers.h"

namespace
{
	FName GetLegacySpeakerTag(FName Id)
	{
		const FString Tag = TEXT("Speaker.") + Id.ToString();
		return Tag.Len() < NAME_SIZE ? FName(*Tag) : NAME_None;
	}

	bool IsLiveLegacySpeakerBinding(const UMovieScene& Scene, const FMovieSceneObjectBindingID& Binding)
	{
		return Binding.IsValid() && (!Binding.IsFixedBinding() || Binding.GetRelativeSequenceID() != MovieSceneSequenceID::Root ||
			Scene.FindBinding(Binding.GetGuid()));
	}
}

TArray<FString> UNarrativeCutsceneNodeInfo::GetMarkIDOptions() const
{
	return UNarrativeSequenceMarks::GetMarkIDs(Cutscene);
}

bool UNarrativeCutsceneNodeInfo::ResolveMarkPlan(FDialogueSequenceMarkPlan& Plan, FString& Diagnostic) const
{
	return UNarrativeSequenceMarks::BuildPlan(Cutscene, StartMarkID, Plan, Diagnostic);
}

TArray<FName> UNarrativeCutsceneNodeInfo::GetSpeakerSlotNames() const
{
	TSet<FName> UsedIds = UNarrativeSequenceSpeakers::GetSubtitleIds(Cutscene);
	const UMovieScene* Scene = Cutscene ? Cutscene->GetMovieScene() : nullptr;
	if (const auto* Data = UNarrativeSequenceSpeakers::Find(Cutscene))
	{
		for (const auto& [Id, Binding] : Data->Bindings)
		{
			if (!Id.IsNone() && Scene && Binding.IsValid() && Scene->FindBinding(Binding)) { UsedIds.Add(Id); }
		}
	}
	else if (Scene)
	{
		for (const auto& Pair : Scene->AllTaggedBindings())
		{
			const FString Name = Pair.Key.ToString();
			if (Name.StartsWith(TEXT("Speaker.")) && Name.Len() > 8 && Algo::AnyOf(Pair.Value.IDs,
				[Scene](const auto& Binding) { return IsLiveLegacySpeakerBinding(*Scene, Binding); }))
			{
				const FName Id(*Name.RightChop(8));
				if (!Id.IsNone()) { UsedIds.Add(Id); }
			}
		}
	}
	TArray<FName> Slots = UsedIds.Array();
	Slots.Sort(FNameLexicalLess());
	return Slots;
}

FGuid UNarrativeCutsceneNodeInfo::GetSpeakerAssignment(FName Id) const
{
	if (const FGuid* Assigned = SpeakerAssignments.Find(Id)) { return *Assigned; }
	const FName LegacyTag = GetLegacySpeakerTag(Id);
	return LegacyTag.IsNone() ? FGuid() : SpeakerAssignments.FindRef(LegacyTag);
}

bool UNarrativeCutsceneNodeInfo::ResolveSpeakerBindings(
	const UDialogue* Definition, TArray<FDialogueSequenceSpeakerBinding>& Bindings, FString& Diagnostic) const
{
	Bindings.Reset();
	const auto Slots = GetSpeakerSlotNames();
	if (Slots.IsEmpty()) { return true; }

	const UMovieScene* Scene = Cutscene->GetMovieScene();
	const auto* Data = UNarrativeSequenceSpeakers::Find(Cutscene);
	TSet<FGuid> UsedActorSpeakers;
	TSet<FGuid> UsedObjects;
	TArray<FDialogueSequenceSpeakerBinding> Plan;
	for (FName Slot : Slots)
	{
		const FString Name = Slot.ToString();
		FGuid ObjectGuid;
		if (Data)
		{
			ObjectGuid = Data->Bindings.FindRef(Slot);
			if (ObjectGuid.IsValid() && (!Scene || !Scene->FindBinding(ObjectGuid))) { ObjectGuid.Invalidate(); }
		}
		else
		{
			const auto* Tagged = Scene->AllTaggedBindings().Find(GetLegacySpeakerTag(Slot));
			if (Tagged)
			{
				const auto IDs = Tagged->IDs.FilterByPredicate([Scene](const auto& Binding) { return IsLiveLegacySpeakerBinding(*Scene, Binding); });
				if (IDs.Num() > 1 || (IDs.Num() == 1 && (!IDs[0].IsFixedBinding() || IDs[0].GetRelativeSequenceID() != MovieSceneSequenceID::Root)))
				{
					Diagnostic = FString::Printf(TEXT("Sequence Speaker ID '%s' needs exactly one root Sequence binding."), *Name);
					return false;
				}
				if (!IDs.IsEmpty()) { ObjectGuid = IDs[0].GetGuid(); }
			}
		}
		const bool bReplaceable = UNarrativeSequenceSpeakers::IsReplaceable(Cutscene, ObjectGuid);
		if (ObjectGuid.IsValid() && !bReplaceable && !UNarrativeSequenceSpeakers::IsSpawnable(Cutscene, ObjectGuid))
		{
			Diagnostic = FString::Printf(TEXT("Sequence Speaker ID '%s' must refer to a Spawnable or Replaceable Actor."), *Name);
			return false;
		}
		const FGuid SpeakerGuid = GetSpeakerAssignment(Slot);
		const auto* Speaker = SpeakerGuid.IsValid() && Definition ? Definition->Speakers.FindByPredicate(
			[SpeakerGuid](const FSpeakerData& Entry) { return Entry.SpeakerGuid == SpeakerGuid; }) : nullptr;
		if (!Speaker)
		{
			Diagnostic = FString::Printf(TEXT("Choose a Dialogue Speaker for Sequence Speaker ID '%s'."), *Name);
			return false;
		}
		FMovieSceneObjectBindingID Binding;
		if (ObjectGuid.IsValid())
		{
			if (UsedActorSpeakers.Contains(SpeakerGuid) || UsedObjects.Contains(ObjectGuid))
			{
				Diagnostic = FString::Printf(TEXT("Sequence Speaker ID '%s' repeats a Speaker or an Actor binding."), *Name);
				return false;
			}
			UsedActorSpeakers.Add(SpeakerGuid);
			UsedObjects.Add(ObjectGuid);
			Binding = UE::MovieScene::FFixedObjectBindingID(ObjectGuid, MovieSceneSequenceID::Root);
		}
		Plan.Add({ SpeakerGuid, Binding, Slot, bReplaceable });
	}
	Bindings = MoveTemp(Plan);
	return true;
}
