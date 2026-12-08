// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "DataTypes/RPGId.h"
#include "UObject/Interface.h"
#include "EnemyEncounter.generated.h"

USTRUCT(BlueprintType)
struct RPGCORE_API FEnemyEncounterKey
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="Enemy Encounter", meta=(IdType="GameZone"))
	FRPGId ZoneId;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, SaveGame, Category="Enemy Encounter")
	FName EncounterId;

	static FEnemyEncounterKey FromWorld(const UWorld* World, FName EncounterId);
	bool IsValid() const { return ZoneId.IsValid() && !EncounterId.IsNone(); }
	bool operator==(const FEnemyEncounterKey& Other) const { return ZoneId == Other.ZoneId && EncounterId == Other.EncounterId; }
};

inline uint32 GetTypeHash(const FEnemyEncounterKey& Key)
{
	return HashCombine(GetTypeHash(Key.ZoneId.Id), GetTypeHash(Key.EncounterId));
}

template<>
struct TStructOpsTypeTraits<FEnemyEncounterKey> : TStructOpsTypeTraitsBase2<FEnemyEncounterKey>
{
	enum { WithIdenticalViaEquality = true };
};

UINTERFACE(MinimalAPI, meta=(CannotImplementInterfaceInBlueprint))
class UEnemyEncounterProvider : public UInterface
{
	GENERATED_BODY()
};

class RPGCORE_API IEnemyEncounterProvider
{
	GENERATED_BODY()

public:
	static IEnemyEncounterProvider* Find(const UWorld* World);
	virtual bool IsEnemyEncounterCleared(const UWorld& World, const FEnemyEncounterKey& Key) const = 0;
	virtual bool ClearEnemyEncounter(UWorld& World, const FEnemyEncounterKey& Key, bool bRetireLiveMembers) = 0;
};
