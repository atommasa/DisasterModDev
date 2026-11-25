// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "Abilities/AbilityDataTypes.h"
#include "AbilitySelectionTypes.generated.h"

class ABaseCharacter;

UENUM(BlueprintType)
enum class EAbilitySelectionSource : uint8
{
	Equipped,
	Learned
};

// Snapshot of a learned, AI-eligible ability. Availability is not an activation guarantee.
USTRUCT(BlueprintType)
struct RPGCORE_API FAbilitySelectionCandidate
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintReadOnly, Category = "Ability")
	FAbilityData AbilityData;

	// Authored ability tags copied from AbilityAsset, separate from owner state and equipment input tags.
	UPROPERTY(BlueprintReadOnly, Category = "Ability")
	FGameplayTagContainer AbilityTags;

	UPROPERTY(BlueprintReadOnly, Category = "Ability")
	bool bIsEquipped = false;

	UPROPERTY(BlueprintReadOnly, Category = "Ability")
	FGameplayTagContainer EquippedInputTags;

	UPROPERTY(BlueprintReadOnly, Category = "Ability")
	bool bIsActive = false;

	// Includes GAS activation checks and excludes abilities already active; does not check attack tokens, navigation, or target data.
	UPROPERTY(BlueprintReadOnly, Category = "Ability")
	bool bCanActivate = false;
};

USTRUCT(BlueprintType)
struct RPGCORE_API FAbilitySelectionContext
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintReadOnly, Category = "Ability")
	TObjectPtr<ABaseCharacter> Character = nullptr;

	// Optional action target. This does not change the character's engagement target or send GAS target data.
	UPROPERTY(BlueprintReadOnly, Category = "Ability")
	TObjectPtr<AActor> TargetActor = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "Ability")
	EAbilitySelectionSource Source = EAbilitySelectionSource::Equipped;

	UPROPERTY(BlueprintReadOnly, Category = "Ability")
	TArray<FAbilitySelectionCandidate> Candidates;
};
