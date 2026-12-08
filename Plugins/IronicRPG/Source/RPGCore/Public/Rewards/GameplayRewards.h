// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "DataTypes/RPGId.h"
#include "UObject/Interface.h"
#include "GameplayRewards.generated.h"

USTRUCT(BlueprintType)
struct RPGCORE_API FItemReward
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Rewards", meta=(IdType="Item"))
	FRPGId ItemId;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Rewards", meta=(ClampMin="1"))
	int32 Quantity = 1;
};

USTRUCT(BlueprintType)
struct RPGCORE_API FCharacterExperienceReward
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Rewards", meta=(IdType="Character"))
	FRPGId CharacterId;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Rewards", meta=(ClampMin="1"))
	int32 Experience = 1;
};

USTRUCT(BlueprintType)
struct RPGCORE_API FGameplayRewards
{
	GENERATED_BODY()

public:
	bool IsEmpty() const { return Items.IsEmpty() && CharacterExperience.IsEmpty(); }

public:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Rewards")
	TArray<FItemReward> Items;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Rewards")
	TArray<FCharacterExperienceReward> CharacterExperience;
};

UINTERFACE(MinimalAPI, meta=(CannotImplementInterfaceInBlueprint))
class UGameplayRewardReceiver : public UInterface
{
	GENERATED_BODY()
};

class RPGCORE_API IGameplayRewardReceiver
{
	GENERATED_BODY()

public:
	// Returns false when the requested rewards could not be granted. No entries are committed on failure.
	virtual bool GrantRewards(const FGameplayRewards& Rewards, FString& Diagnostic) = 0;
};
