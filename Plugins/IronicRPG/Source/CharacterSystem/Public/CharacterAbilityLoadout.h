// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "Abilities/AbilityDataTypes.h"
#include "CharacterAbilityLoadout.generated.h"

USTRUCT(BlueprintType)
struct CHARACTERSYSTEM_API FCharacterAbilitySlot
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Ability")
	FGameplayTag Slot;

	UPROPERTY(BlueprintReadOnly, Category="Ability", meta=(IdType="Ability"))
	FRPGId AbilityId;
};

USTRUCT(BlueprintType)
struct CHARACTERSYSTEM_API FCharacterAbilityChoice
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Ability", meta=(IdType="Ability"))
	FRPGId AbilityId;

	UPROPERTY(BlueprintReadOnly, Category="Ability")
	int32 Level = 1;

	UPROPERTY(BlueprintReadOnly, Category="Ability")
	bool bInnate = false;

	UPROPERTY(BlueprintReadOnly, Category="Ability")
	EAbilitySlotResult Eligibility = EAbilitySlotResult::AbilityNotLearned;
};

USTRUCT(BlueprintType)
struct CHARACTERSYSTEM_API FCharacterAbilityLoadout
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Ability")
	EAbilitySlotResult Result = EAbilitySlotResult::CharacterUnavailable;

	UPROPERTY(BlueprintReadOnly, Category="Ability")
	bool bCanEdit = false;

	UPROPERTY(BlueprintReadOnly, Category="Ability")
	TArray<FCharacterAbilitySlot> Slots;

	UPROPERTY(BlueprintReadOnly, Category="Ability")
	TArray<FCharacterAbilityChoice> Abilities;
};
