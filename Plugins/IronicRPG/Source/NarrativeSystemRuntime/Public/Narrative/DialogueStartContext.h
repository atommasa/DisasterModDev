// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Narrative/DialogueStartSelection.h"
#include "DialogueStartContext.generated.h"

UENUM(BlueprintType)
enum class EDialoguePointRotationMode : uint8
{
	YawOnly,
	FullRotation
};

USTRUCT(BlueprintType)
struct NARRATIVESYSTEMRUNTIME_API FDialogueActorPlacement
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Narrative")
	TSoftObjectPtr<AActor> Actor;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Narrative")
	FTransform WorldTransform;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Narrative")
	EDialoguePointRotationMode RotationMode = EDialoguePointRotationMode::YawOnly;
};

// Per-request scene references. Playback never loads actors through these references.
USTRUCT(BlueprintType)
struct NARRATIVESYSTEMRUNTIME_API FDialogueStartContext
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Narrative")
	TSoftObjectPtr<AActor> SourceActor;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Narrative")
	TMap<FGuid, TSoftObjectPtr<AActor>> SpeakerActors;

	// Optional loaded actors participating for the entire playback. References never load or spawn actors.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Narrative")
	TArray<TSoftObjectPtr<AActor>> AdditionalParticipants;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Narrative")
	TArray<FGuid> SpeakersStagedAtStart;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Narrative")
	TMap<FGameplayTag, TSoftObjectPtr<AActor>> CameraActors;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Narrative")
	TMap<FName, FTransform> Points;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Narrative")
	TArray<FDialogueActorPlacement> Placements;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Narrative")
	FDialogueStartSelection StartSelection;
};
