// Copyright Ironic Studio. All Rights Reserved.


#include "Nodes/NarrativeDialogueNodeInfo.h"
#include "Narrative/Dialogue.h"
#include "Assets/RPGAssetLibrary.h"
#include "Characters/CharacterAsset.h"

namespace
{
	bool TryGetSpeakerName(const FSpeakerData& Speaker, FText& Name)
	{
		if (Speaker.SpeakerSource != ESpeakerSource::CharacterId)
		{
			Name = Speaker.SpeakerName;
			return true;
		}
		// Compilation and graph titles must not trigger nested Blueprint compilation by loading character assets.
		if (UAssetManager::IsInitialized())
		{
			if (const auto* Character = URPGAssetLibrary::GetRPGAsset<UCharacterAsset>(Speaker.SpeakerId))
			{
				Name = Character->GetDisplayName();
				return true;
			}
		}
		return false;
	}
}

FText UNarrativeDialogueNodeInfo::GetSpeakerDisplayName(const UDialogue* Definition) const
{
	if (Definition && SpeakerGuid.IsValid())
	{
		for (const FSpeakerData& Speaker : Definition->Speakers)
		{
			FText Name;
			if (Speaker.SpeakerGuid == SpeakerGuid && TryGetSpeakerName(Speaker, Name)) { return Name; }
		}
	}
	return SpeakerName;
}

#if WITH_EDITOR
bool UNarrativeDialogueNodeInfo::SynchronizeSpeaker(const UDialogue* Definition)
{
	if (!Definition) { return false; }
	const FSpeakerData* Match = nullptr;
	for (const FSpeakerData& Speaker : Definition->Speakers)
	{
		FText Name;
		if (!SpeakerGuid.IsValid() && !TryGetSpeakerName(Speaker, Name)) { return false; }
		const bool bMatches = SpeakerGuid.IsValid() ? Speaker.SpeakerGuid == SpeakerGuid :
			!SpeakerName.IsEmpty() && Name.EqualTo(SpeakerName);
		if (bMatches)
		{
			if (Match) { return false; }
			Match = &Speaker;
		}
	}
	if (!Match || !Match->SpeakerGuid.IsValid()) { return false; }
	FText Name = SpeakerName;
	TryGetSpeakerName(*Match, Name);
	if (SpeakerGuid == Match->SpeakerGuid && SpeakerName.EqualTo(Name)) { return false; }
	Modify();
	SpeakerGuid = Match->SpeakerGuid;
	SpeakerName = Name;
	MarkPackageDirty();
	return true;
}
#endif

FDialogueAnimationSettings UNarrativeDialogueNodeInfo::GetAnimationSettings() const
{
	FDialogueAnimationSettings Result = Animation;
	if (Result.Montage.IsNull()) { Result.Montage = DialogueLine.DialogueMontage; }
	return Result;
}

void UNarrativeDialogueNodeInfo::PostLoad()
{
	Super::PostLoad();
	if (Animation.Montage.IsNull()) { Animation.Montage = DialogueLine.DialogueMontage; }
	DialogueLine.DialogueMontage.Reset();
}
