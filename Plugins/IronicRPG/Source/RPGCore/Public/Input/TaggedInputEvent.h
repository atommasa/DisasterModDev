// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "TaggedInputEvent.generated.h"

UENUM(BlueprintType)
enum class ETaggedInputPhase : uint8
{
	Pressed,
	Released,
	Cancelled
};

// A digital press and its terminal event share both IDs. IDs identify a local source; they are not network authority.
USTRUCT(BlueprintType)
struct RPGCORE_API FTaggedInputEvent
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadOnly, Category="Input")
	FGameplayTag InputTag;
	UPROPERTY(BlueprintReadOnly, Category="Input")
	ETaggedInputPhase Phase = ETaggedInputPhase::Pressed;
	UPROPERTY(BlueprintReadOnly, Category="Input")
	FGuid SourceID;
	UPROPERTY(BlueprintReadOnly, Category="Input")
	FGuid PressID;
};
