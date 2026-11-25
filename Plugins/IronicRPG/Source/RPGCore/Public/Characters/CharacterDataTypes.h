// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameplayEffect.h"
#include "GameplayTagContainer.h"
#include "DataTypes/RPGId.h"
#include "Abilities/AbilityDataTypes.h"
#include "Items/EquipmentTypes.h"
#include "CharacterDataTypes.generated.h"

/**
 * The persistent data used to initialize and restore a character instance.
 */
USTRUCT(BlueprintType)
struct RPGCORE_API FCharacterSaveData
{
    GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadOnly, SaveGame, Category="Equipment")
	FEquipmentSaveData Equipment;

public:
	// An empty selection follows the character definition; legacy saves can still carry CharacterMesh.
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, SaveGame, meta=(IdType="Appearance"))
	FRPGId AppearanceId;

	// Simple model default and compatible saved mesh selection. Successful appearance swaps clear the saved fallback.
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, SaveGame, meta=(AssetBundles="Character", DisplayName="Skeletal Mesh"))
	TObjectPtr<class USkeletalMesh> CharacterMesh = nullptr;

	// Array of abilities the character has learned
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, SaveGame)
	TArray<FAbilityData> LearnedAbilities;

	// Map of input IDs to equipped abilities
	UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, SaveGame, meta=(Categories = "Input", IdType = "Ability"))
	TMap<FGameplayTag, FRPGId> EquippedAbilities;

	// Persistent attribute bases, including permanent growth and current resource consumption; excludes active modifiers.
    UPROPERTY(EditDefaultsOnly, BlueprintReadWrite, SaveGame)
    TMap<FGameplayAttribute, float> Attributes;

	// Indicates whether this data is to save to or load from a save file
	UPROPERTY(BlueprintReadOnly, SaveGame)
	bool bIsSaveData = false;

};

/*
 * Struct  
 */
USTRUCT(BlueprintType)
struct RPGCORE_API FCharacterAnimInput
{
	GENERATED_BODY()

	FCharacterAnimInput() = default;

	// The gameplay tag representing the animation type
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	FGameplayTagContainer AnimTagContainer = FGameplayTagContainer::EmptyContainer;

	// The direction value for the animation
	UPROPERTY(EditAnywhere, BlueprintReadOnly, meta = (ClampMin = "-180.0", ClampMax = "180.0"))
	float Direction = 0.f;

	// Is the character in air
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	bool bIsInAir = false;
};

/*
 * Struct to define an animation montage entry for a character.
 */
USTRUCT(BlueprintType)
struct FCharacterAnimEntry
{
	GENERATED_BODY()

	FCharacterAnimEntry() = default;

	// The animation montage to play.
	UPROPERTY(BlueprintReadOnly)
	TSoftObjectPtr<UAnimMontage> Montage = nullptr;

	// The play rate of the montage.
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float PlayRate = 1.0f;

	// The section of the montage to start from.
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FName StartSection = NAME_None;

	// Whether to stop the montage when the ability ends.
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	bool bStopWhenAbilityEnds = true;

	// The scale applied to root motion translation from the montage.
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float AnimRootMotionTranslationScale = 1.f;

	// The time in seconds to start the montage from.
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float StartTimeSeconds = 0.f;

	// Whether to allow interruption after blend out.
	UPROPERTY(EditAnywhere, BlueprintReadOnly)
	bool bAllowInterruptAfterBlendOut = false;

	// Check if the montage is valid
	bool IsValid() const { return Montage != nullptr; }

};
