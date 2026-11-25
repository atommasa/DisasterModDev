// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "Subsystems/RPGWorldSubsystem.h"
#include "Engine/TimerHandle.h"
#include "CombatSubsystem.generated.h"

struct FCombatGroupState;
struct FCombatParticipationInfo;
class APawn;
class AController;
class APlayerController;
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnCombatGroupsChanged);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnCombatTargetsChanged);

UENUM(BlueprintType)
enum class ECombatTargetMode : uint8 { Uncontrolled, AI, Player };

/** Authority-local combat relationships. Membership does not grant perception or change individual combat state. */
UCLASS(Blueprintable)
class COMBATSYSTEM_API UCombatSubsystem : public URPGWorldSubsystem
{
	GENERATED_BODY()
public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	/** Records a hostile relationship. Repeated registration succeeds without duplicating it. */
	UFUNCTION(BlueprintCallable, Category = "RPG|Combat Groups")
	bool RegisterEngagement(AActor* Initiator, AActor* Opponent);

	/** Joins a friendly participant already in a combat group; does not alert unrelated nearby actors. */
	UFUNCTION(BlueprintCallable, Category = "RPG|Combat Groups")
	bool JoinCombatWith(AActor* Supporter, AActor* Participant);

	/** Removes all relationships of an actor, then splits or closes the affected groups. */
	UFUNCTION(BlueprintCallable, Category = "RPG|Combat Groups")
	bool RemoveParticipant(AActor* Participant);

	/** Invalid GUID means no current group. IDs may change after merging or splitting. */
	UFUNCTION(BlueprintPure, Category = "RPG|Combat Groups")
	FGuid GetCombatGroupId(AActor* Participant) const;

	UFUNCTION(BlueprintPure, Category = "RPG|Combat Groups")
	TArray<AActor*> GetGroupParticipants(FGuid GroupId) const;

	/** Living hostile participants in the actor's group, regardless of its current Sight. No locations are supplied. */
	UFUNCTION(BlueprintPure, Category = "RPG|Combat Groups")
	TArray<AActor*> GetCombatOpponents(AActor* Participant) const;

	/** Living group participants with the exact same valid TeamTag, including self unless excluded. */
	UFUNCTION(BlueprintPure, Category = "RPG|Combat Groups")
	TArray<AActor*> GetCombatTeamMembers(AActor* Participant, bool bIncludeSelf = true) const;

	/** Queries group membership rather than the individual combat flag. IncludeParty checks the controlled pawn's actual party. */
	UFUNCTION(BlueprintPure, Category = "RPG|Combat Groups")
	bool IsPlayerInCombat(APlayerController* PlayerController, bool bIncludeParty = true) const;

	/** Only the currently player-controlled character may set this. Null explicitly clears its target. */
	UFUNCTION(BlueprintCallable, Category = "RPG|Combat Targets")
	bool SetPlayerCombatTarget(AActor* Character, AActor* Target, bool bPinTarget = true);

	UFUNCTION(BlueprintCallable, Category = "RPG|Combat Targets")
	bool ClearCombatTarget(AActor* Character);

	UFUNCTION(BlueprintPure, Category = "RPG|Combat Targets")
	AActor* GetCombatTarget(AActor* Character) const;

	UFUNCTION(BlueprintPure, Category="RPG|Combat Targets")
	bool IsCombatTargetPinned(AActor* Character) const;

	UFUNCTION(BlueprintPure, Category = "RPG|Combat Targets")
	ECombatTargetMode GetCombatTargetMode(AActor* Character) const;

	/** Includes AI and players. The caller filters actual party membership; groups alone do not define a party. */
	UFUNCTION(BlueprintPure, Category = "RPG|Combat Targets")
	TArray<AActor*> GetTargetingActors(AActor* Target) const;

	UFUNCTION(BlueprintPure, Category = "RPG|Combat Targets")
	int32 CountTargetingActors(AActor* Target, const TArray<AActor*>& Characters) const;

public:
	/** Fired after a changed graph is fully committed. Requery IDs and membership in response. */
	UPROPERTY(BlueprintAssignable, Category = "RPG|Combat Groups")
	FOnCombatGroupsChanged OnCombatGroupsChanged;

	UPROPERTY(BlueprintAssignable, Category = "RPG|Combat Targets")
	FOnCombatTargetsChanged OnCombatTargetsChanged;

	/** Inferred attacks and incoming AI-to-player handoff remain useful for this game-time interval. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RPG|Combat Targets", meta=(ClampMin="0.0", Units="s"))
	float PlayerTargetHoldTime = 3.0f;

protected:
	virtual bool DoesSupportWorldType(EWorldType::Type WorldType) const override;

private:
	bool CanParticipate(const AActor* Actor) const;
	bool AddRelationship(AActor* A, AActor* B, bool bHostile);
	void RebuildGroups();
	void PublishCombatGroupsChanged();
	FCombatParticipationInfo QueryCombatParticipation(AActor* Character) const;
	void HandleAvailabilityChanged();
	void SyncSubscriptions();
	bool SetCombatTarget(AActor* Character, AActor* Target, bool bPinned);
	void HandleAITargetChanged(AActor* Character, AActor* Target);
	void RefreshTargetTimer();
	void HandleTargetExpiry();
	UFUNCTION()
	void HandleControllerChanged(APawn* Pawn, AController* OldController, AController* NewController);
	UFUNCTION()
	void HandleParticipantEndPlay(AActor* Actor, EEndPlayReason::Type Reason);

private:
	TSharedPtr<FCombatGroupState> State;
	FDelegateHandle SignalSubscription;
	FDelegateHandle AITargetSubscription;
	FTimerHandle TargetExpiryTimer;
};
