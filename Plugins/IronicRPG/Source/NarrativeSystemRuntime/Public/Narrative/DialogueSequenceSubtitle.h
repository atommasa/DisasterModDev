// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "DataTypes/RPGId.h"
#include "GameplayTagContainer.h"
#include "DialogueSequenceSubtitle.generated.h"

// Content shared by subtitle Sections and legacy Event Track requests. The sequence owns audio and timing.
USTRUCT(BlueprintType)
struct NARRATIVESYSTEMRUNTIME_API FDialogueSequenceSubtitle
{
	GENERATED_BODY()

public:
	// Optional legacy Event Track key. Sections use their own runtime instance handle instead.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Subtitle")
	FName SubtitleId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Subtitle", meta=(MultiLine=true))
	FText Text;

	// Resolves one participant in the active Dialogue. Leave both identities empty for a literal narrator name.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Speaker", meta=(IdType="Character"))
	FRPGId SpeakerId;

	// Takes precedence over Character ID; supports participants that use literal names or other sources.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Speaker", AdvancedDisplay)
	FGuid SpeakerGuid;

	// Resolves through the Play Sequence node's assignment for this Level Sequence.
	UPROPERTY(EditAnywhere, Category="Speaker", meta=(DisplayName="Speaker ID"))
	FName SequenceSpeakerId;

	// Optional display override; also supplies the name when no participant identity is requested.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Speaker")
	FText SpeakerName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Subtitle")
	FGameplayTag PresentationTag;
};
