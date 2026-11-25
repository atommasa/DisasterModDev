// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "Nodes/NarrativeNodeInfo.h"
#include "NarrativeMoveSpeakerNodeInfo.generated.h"

USTRUCT(BlueprintType)
struct NARRATIVESYSTEMRUNTIME_API FDialogueSpeakerMoveSettings
{
	GENERATED_BODY()

public:
	bool Validate(FString& Diagnostic) const;

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Movement", meta=(DisplayName="Speaker"))
	FGuid SpeakerGuid;

	// Name of a point supplied by the dialogue start context, typically from a Dialogue Trigger.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Movement")
	FName PointName;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Movement", meta=(ClampMin="1.0", Units="cm"))
	float AcceptanceRadius = 50.f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Movement", meta=(ClampMin="0.1", Units="s"))
	float Timeout = 15.f;
};

UCLASS(BlueprintType)
class NARRATIVESYSTEMRUNTIME_API UNarrativeMoveSpeakerNodeInfo : public UNarrativeNodeInfo
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Movement")
	FDialogueSpeakerMoveSettings Movement;
};
