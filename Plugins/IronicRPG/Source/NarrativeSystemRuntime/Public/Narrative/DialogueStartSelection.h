// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "DialogueStartSelection.generated.h"

UENUM(BlueprintType)
enum class EDialogueStartMode : uint8
{
	Auto,
	Default,
	Specific
};

USTRUCT(BlueprintType)
struct NARRATIVESYSTEMRUNTIME_API FDialogueStartSelection
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Dialogue")
	EDialogueStartMode Mode = EDialogueStartMode::Auto;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Dialogue", meta=(EditCondition="Mode == EDialogueStartMode::Specific", EditConditionHides))
	FGuid StartId;
};

USTRUCT(BlueprintType)
struct NARRATIVESYSTEMRUNTIME_API FDialogueStartOption
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Dialogue")
	FGuid StartId;

	UPROPERTY(BlueprintReadOnly, Category="Dialogue")
	FName Name;
};
