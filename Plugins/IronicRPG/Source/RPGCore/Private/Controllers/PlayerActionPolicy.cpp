// Copyright Ironic Studio. All Rights Reserved.

#include "Controllers/PlayerActionPolicy.h"

#include "Engine/World.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/PlayerController.h"

namespace RPGPlayerActions
{
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(Root, "Player.Action", "Actions governed by the player action policy.")
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(EditParty, "Player.Action.EditParty", "Edit the active party roster or its order.")
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(EditQuickCombatItems, "Player.Action.EditQuickCombatItems", "Edit Quick Combat Item slots.")
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(EditEquipment, "Player.Action.EditEquipment", "Change or remove equipped items.")
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(EditSkills, "Player.Action.EditSkills", "Edit equipped skill slots.")
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(UseInventoryItem, "Player.Action.UseInventoryItem", "Use an item directly from the inventory.")
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(SaveGame, "Player.Action.SaveGame", "Manually save to a game slot.")
	UE_DEFINE_GAMEPLAY_TAG_COMMENT(LoadGame, "Player.Action.LoadGame", "Load a game slot from active gameplay.")

	bool IsActionTag(FGameplayTag Action)
	{
		return Action != Root && Action.MatchesTag(Root);
	}
}

FPlayerActionAvailability UPlayerActionLibrary::GetPlayerActionAvailability(const APlayerController* Player, FGameplayTag Action)
{
	if (!RPGPlayerActions::IsActionTag(Action))
	{
		return FPlayerActionAvailability::Blocked(NSLOCTEXT("PlayerActions", "InvalidAction", "This player action is invalid."));
	}
	if (!IsValid(Player) || Player->IsActorBeingDestroyed() || !Player->GetWorld())
	{
		return FPlayerActionAvailability::Blocked(NSLOCTEXT("PlayerActions", "PlayerUnavailable", "The player is not ready."));
	}
	const auto* Policy = Cast<IPlayerActionPolicy>(Player->GetWorld()->GetAuthGameMode());
	return Policy ? Policy->QueryPlayerAction(Action, *Player) : FPlayerActionAvailability{};
}
