// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "LevelSequence.h"
#include "LevelSequenceDirector.h"
#include "Narrative/NarrativeSequenceLibrary.h"
#include "NarrativeSequenceSubtitleTestTypes.generated.h"

UCLASS()
class UNarrativeSubtitleTestDirector : public ULevelSequenceDirector
{
	GENERATED_BODY()

public:
	UFUNCTION()
	void First()
	{
		FDialogueSequenceSubtitle Subtitle;
		Subtitle.SubtitleId = TEXT("A");
		Subtitle.SpeakerName = FText::FromString(TEXT("Guide"));
		Subtitle.Text = FText::FromString(TEXT("First event subtitle"));
		UNarrativeSequenceLibrary::ShowDialogueSubtitle(this, Subtitle);
	}

	UFUNCTION()
	void Second()
	{
		FDialogueSequenceSubtitle Subtitle;
		Subtitle.SubtitleId = TEXT("B");
		Subtitle.SpeakerName = FText::FromString(TEXT("Player"));
		Subtitle.Text = FText::FromString(TEXT("Second event subtitle"));
		UNarrativeSequenceLibrary::ShowDialogueSubtitle(this, Subtitle);
	}

	UFUNCTION()
	void ClearFirst() { UNarrativeSequenceLibrary::ClearDialogueSubtitle(this, TEXT("A")); }

	UFUNCTION()
	void ClearSecond() { UNarrativeSequenceLibrary::ClearDialogueSubtitle(this, TEXT("B")); }
};

UCLASS()
class UNarrativeSubtitleTestSequence : public ULevelSequence
{
	GENERATED_BODY()

public:
	UNarrativeSubtitleTestSequence() { DirectorClass = UNarrativeSubtitleTestDirector::StaticClass(); }
};
