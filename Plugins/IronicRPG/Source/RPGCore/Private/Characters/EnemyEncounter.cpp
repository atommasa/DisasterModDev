// Copyright Ironic Studio. All Rights Reserved.
#include "Characters/EnemyEncounter.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Levels/RPGWorldSettings.h"
#include "Subsystems/GameInstanceSubsystem.h"

FEnemyEncounterKey FEnemyEncounterKey::FromWorld(const UWorld* World, FName EncounterId)
{
	const auto* Settings = World ? Cast<ARPGWorldSettings>(World->GetWorldSettings()) : nullptr;
	FEnemyEncounterKey Key;
	if (Settings)
	{
		Key.ZoneId = Settings->GetGameZoneId();
		Key.EncounterId = EncounterId;
	}
	return Key;
}

IEnemyEncounterProvider* IEnemyEncounterProvider::Find(const UWorld* World)
{
	const UGameInstance* Game = World && World->IsGameWorld() ? World->GetGameInstance() : nullptr;
	IEnemyEncounterProvider* Provider = nullptr;
	if (Game)
	{
		Game->ForEachSubsystem<UGameInstanceSubsystem>([&Provider](UGameInstanceSubsystem* Subsystem)
		{
			if (!Provider) { Provider = Cast<IEnemyEncounterProvider>(Subsystem); }
		});
	}
	return Provider;
}
