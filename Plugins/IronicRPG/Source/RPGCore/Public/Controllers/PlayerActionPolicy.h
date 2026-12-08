// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "NativeGameplayTags.h"
#include "UObject/Interface.h"
#include "PlayerActionPolicy.generated.h"

class APlayerController;

namespace RPGPlayerActions
{
	RPGCORE_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Root)
	RPGCORE_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(EditParty)
	RPGCORE_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(EditQuickCombatItems)
	RPGCORE_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(EditEquipment)
	RPGCORE_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(EditSkills)
	RPGCORE_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(UseInventoryItem)
	RPGCORE_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(SaveGame)
	RPGCORE_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(LoadGame)

	RPGCORE_API bool IsActionTag(FGameplayTag Action);
}

USTRUCT(BlueprintType)
struct RPGCORE_API FPlayerActionAvailability
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category="Player Action")
	bool bAllowed = true;

	UPROPERTY(BlueprintReadOnly, Category="Player Action")
	FText Reason;

	static FPlayerActionAvailability Blocked(const FText& Reason) { return {false, Reason}; }
};

UINTERFACE(MinimalAPI, meta=(CannotImplementInterfaceInBlueprint))
class UPlayerActionPolicy : public UInterface
{
	GENERATED_BODY()
};

/** Supplies the current rules to player-facing requests across gameplay modules. */
class RPGCORE_API IPlayerActionPolicy
{
	GENERATED_BODY()

public:
	virtual FPlayerActionAvailability QueryPlayerAction(FGameplayTag Action, const APlayerController& Player) const = 0;
	virtual bool AllowsGameSaveWrites() const { return true; }
};

UINTERFACE(MinimalAPI, meta=(CannotImplementInterfaceInBlueprint))
class UPlayerDialogueState : public UInterface
{
	GENERATED_BODY()
};

class RPGCORE_API IPlayerDialogueState
{
	GENERATED_BODY()

public:
	virtual bool IsPlayerDialogueActive() const = 0;
};

UCLASS()
class RPGCORE_API UPlayerActionLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintPure, Category="RPG|Player Actions", meta=(GameplayTagFilter="Player.Action"))
	static FPlayerActionAvailability GetPlayerActionAvailability(const APlayerController* Player, FGameplayTag Action);
};
