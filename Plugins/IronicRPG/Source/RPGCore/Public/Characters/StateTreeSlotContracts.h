// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "StateTreeExtension.h"
#include "GameplayTagContainer.h"
#include "StateTreeSlotContracts.generated.h"

UENUM(BlueprintType)
enum class EStateTreeSlotRequirement : uint8
{
	Required,
	Optional
};

USTRUCT()
struct RPGCORE_API FStateTreeSlotContract
{
	GENERATED_BODY()
public:
	UPROPERTY()
	FGuid StateId;
	UPROPERTY()
	FGameplayTag StateTag;
	UPROPERTY()
	EStateTreeSlotRequirement Requirement = EStateTreeSlotRequirement::Required;
};

// Compiled, cookable contracts belonging to the StateTree, never to a character instance.
UCLASS()
class RPGCORE_API UStateTreeSlotContracts : public UStateTreeExtension
{
	GENERATED_BODY()
public:
	EStateTreeSlotRequirement GetRequirement(FGuid StateId) const;
public:
	UPROPERTY()
	TArray<FStateTreeSlotContract> Slots;
};
