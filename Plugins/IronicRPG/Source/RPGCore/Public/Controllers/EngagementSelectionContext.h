// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "Characters/CombatSignalSubsystem.h"
#include "EngagementSelectionContext.generated.h"

/** A decision snapshot. Selection may return a Sight or party combat candidate, or null. */
USTRUCT(BlueprintType)
struct RPGCORE_API FEngagementSelectionContext
{
	GENERATED_BODY()
	UPROPERTY(BlueprintReadOnly, Category = "AI|Target Selection")
	TObjectPtr<AActor> Observer = nullptr;
	UPROPERTY(BlueprintReadOnly, Category = "AI|Target Selection")
	TArray<TObjectPtr<AActor>> Candidates;
	/** Valid enemies engaged with actual party members, independent of this observer's Sight. */
	UPROPERTY(BlueprintReadOnly, Category = "AI|Target Selection")
	TArray<TObjectPtr<AActor>> PartyCombatCandidates;
	UPROPERTY(BlueprintReadOnly, Category = "AI|Target Selection")
	TObjectPtr<AActor> CurrentTarget = nullptr;
	/** Registry intent, including control handoff; select it only when it belongs to either valid candidate array. */
	UPROPERTY(BlueprintReadOnly, Category = "AI|Target Selection")
	TObjectPtr<AActor> PreferredCombatTarget = nullptr;
	UPROPERTY(BlueprintReadOnly, Category = "AI|Target Selection")
	bool bInCombat = false;
	UPROPERTY(BlueprintReadOnly, Category = "AI|Target Selection")
	bool bHasCombatSignal = false;
	UPROPERTY(BlueprintReadOnly, Category = "AI|Target Selection")
	ECombatSignalKind CombatSignalKind = ECombatSignalKind::Damage;
	UPROPERTY(BlueprintReadOnly, Category = "AI|Target Selection")
	TObjectPtr<AActor> SignalPartyMember = nullptr;
	// This may be outside Sight. It is a clue, not permission to chase an invisible actor.
	UPROPERTY(BlueprintReadOnly, Category = "AI|Target Selection")
	TObjectPtr<AActor> SignalHostile = nullptr;
};

/** Native data providers add facts without owning selection or depending on the AI controller. */
UINTERFACE(MinimalAPI, meta=(CannotImplementInterfaceInBlueprint))
class UEngagementSelectionContextProvider : public UInterface
{
	GENERATED_BODY()
};

class RPGCORE_API IEngagementSelectionContextProvider
{
	GENERATED_BODY()
public:
	virtual bool GetEngagementCombatSignal(ECombatSignalKind& Kind, AActor*& PartyMember, AActor*& HostileActor) const = 0;
	virtual void GetPartyCombatCandidates(TArray<AActor*>& OutCandidates) const {}
};
