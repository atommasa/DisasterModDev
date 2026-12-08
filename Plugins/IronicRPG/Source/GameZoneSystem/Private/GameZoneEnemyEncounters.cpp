// Copyright Ironic Studio. All Rights Reserved.
#include "GameZoneSubsystem.h"
#include "Characters/Components/CombatComponent.h"
#include "Characters/EnemyGroup.h"
#include "Engine/Level.h"
#include "Engine/World.h"
#include "EngineUtils.h"

bool UGameZoneSubsystem::UsesPendingEncounterLoad(const UWorld* World) const
{
	// The source can still be playing while the saved destination loads asynchronously.
	return PendingEncounterLoad.IsSet() && World && World != EncounterLoadSource.Get() && !PendingTravelMap.IsEmpty() &&
		UWorld::RemovePIEPrefix(World->GetOutermost()->GetName()) == PendingTravelMap;
}

const TSet<FEnemyEncounterKey>& UGameZoneSubsystem::GetClearedEncounters(const UWorld* World) const
{
	return UsesPendingEncounterLoad(World) ? PendingEncounterLoad.GetValue() : ClearedEnemyEncounters;
}

bool UGameZoneSubsystem::IsEncounterCleared(const FEnemyEncounterKey& Key) const
{
	const UWorld* World = GetWorld();
	return World && IsEnemyEncounterCleared(*World, Key);
}

bool UGameZoneSubsystem::IsEnemyEncounterCleared(const UWorld& World, const FEnemyEncounterKey& Key) const
{
	return Key.IsValid() && World.GetGameInstance() == GetGameInstance() && GetClearedEncounters(&World).Contains(Key);
}

bool UGameZoneSubsystem::ClearEnemyEncounter(UWorld& World, const FEnemyEncounterKey& Key, bool bRetireLiveMembers)
{
	if (!Key.IsValid() || World.GetGameInstance() != GetGameInstance() || World.IsNetMode(NM_Client) || World.bIsTearingDown) { return false; }
	auto& Encounters = UsesPendingEncounterLoad(&World) ? PendingEncounterLoad.GetValue() : ClearedEnemyEncounters;
	if (!Encounters.Contains(Key))
	{
		Encounters.Add(Key);
		if (bRetireLiveMembers) { RetireEncounterActors(World, Key); }
	}
	return true;
}

void UGameZoneSubsystem::SuppressClearedPlacedEnemies(UWorld* World, ULevel* Level)
{
	if (!World || !World->IsGameWorld() || World->GetGameInstance() != GetGameInstance() || World->IsNetMode(NM_Client) || !Level) { return; }
	const auto& Encounters = GetClearedEncounters(World);
	if (Encounters.IsEmpty()) { return; }
	FEnemyEncounterKey Key = FEnemyEncounterKey::FromWorld(World, NAME_None);
	if (!Key.ZoneId.IsValid()) { return; }

	// Component registration completes before actor initialization and AI auto-possession.
	TArray<TWeakObjectPtr<AActor>> Suppressed;
	for (AActor* Enemy : Level->Actors)
	{
		if (!IsValid(Enemy) || Enemy->HasActorBegunPlay() || Enemy->GetWorld() != World) { continue; }
		const auto* Combat = Enemy->FindComponentByClass<UCombatComponent>();
		if (!Combat || Combat->PlacedEnemyEncounterId.IsNone()) { continue; }
		Key.EncounterId = Combat->PlacedEnemyEncounterId;
		if (Encounters.Contains(Key)) { Suppressed.Add(Enemy); }
	}
	for (const auto& Enemy : Suppressed) { AEnemyGroup::RemoveEnemy(Enemy.Get()); }
}

void UGameZoneSubsystem::SuppressClearedStreamingEnemies(UWorld* World, const ULevelStreaming*, ULevel* Level)
{
	SuppressClearedPlacedEnemies(World, Level);
}

void UGameZoneSubsystem::RetireEncounterActors(UWorld& World, const FEnemyEncounterKey& Key)
{
	TArray<TWeakObjectPtr<AEnemyGroup>> Groups;
	for (TActorIterator<AEnemyGroup> It(&World); It; ++It)
	{
		if (It->GetEncounterKey() == Key) { Groups.Add(*It); }
	}
	for (const auto& Group : Groups)
	{
		if (auto* LoadedGroup = Group.Get()) { LoadedGroup->RetireLiveMembers(); }
	}
	if (FEnemyEncounterKey::FromWorld(&World, Key.EncounterId) != Key) { return; }
	TArray<TWeakObjectPtr<AActor>> PlacedMembers;
	for (TActorIterator<AActor> It(&World); It; ++It)
	{
		const auto* Combat = It->FindComponentByClass<UCombatComponent>();
		if (Combat && Combat->PlacedEnemyEncounterId == Key.EncounterId && !Combat->IsCharacterDead()) { PlacedMembers.Add(*It); }
	}
	for (const auto& Member : PlacedMembers) { AEnemyGroup::RemoveEnemy(Member.Get()); }
}
