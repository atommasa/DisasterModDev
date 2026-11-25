// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "DataTypes/RPGId.h"
#include "GameplayTagContainer.h"
#include "UObject/Interface.h"
#include "ItemInstanceTypes.generated.h"

USTRUCT(BlueprintType)
struct RPGCORE_API FItemInstanceData
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, SaveGame, Category="Item")
	FGuid InstanceId;

	UPROPERTY(BlueprintReadOnly, SaveGame, Category="Item", meta=(IdType="Item"))
	FRPGId ItemId;

	UPROPERTY(BlueprintReadOnly, SaveGame, Category="Item")
	FGameplayTag InteractionTag;
};

USTRUCT(BlueprintType)
struct RPGCORE_API FItemInteractionRequirement
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Item", meta=(IdType="Item"))
	FRPGId ItemId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Item")
	FGameplayTag InteractionTag;

	bool IsConfigured() const { return ItemId.IsValid() || InteractionTag.IsValid(); }

	bool Matches(const FItemInstanceData& Instance) const
	{
		return ItemId.IsValid() && InteractionTag.IsValid() && ItemId == Instance.ItemId && InteractionTag == Instance.InteractionTag;
	}
};

UINTERFACE(MinimalAPI, meta=(CannotImplementInterfaceInBlueprint))
class UItemInteractionRequirementProvider : public UInterface
{
	GENERATED_BODY()
};

class RPGCORE_API IItemInteractionRequirementProvider
{
	GENERATED_BODY()

public:
	// Returns the configured requirement, or null when the provider has no item gate.
	virtual const FItemInteractionRequirement* GetItemInteractionRequirement() const = 0;
};
