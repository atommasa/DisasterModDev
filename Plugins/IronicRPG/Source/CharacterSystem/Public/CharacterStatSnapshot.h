// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class UCombatComponent;
class UCombatAttributeSet;
class ULevelAttributeSet;

/** Current values from the player's party instance or base values from its saved record. */
struct FCharacterStatSnapshot
{
	TOptional<float> Level;
	TOptional<float> Experience;
	TOptional<float> ExperienceThreshold;
	TOptional<float> Health;
	TOptional<float> MaxHealth;
	TOptional<float> SpiritEnergy;
	TOptional<float> MaxSpiritEnergy;
	TOptional<float> Attack;
	TOptional<float> Defense;
	ULevelAttributeSet* LiveLevelSet = nullptr;
	UCombatAttributeSet* LiveCombatSet = nullptr;
	UCombatComponent* LiveCombat = nullptr;
	bool bLive = false;
};
