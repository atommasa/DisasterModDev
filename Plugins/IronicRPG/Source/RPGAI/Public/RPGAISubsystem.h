// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/TimerHandle.h"
#include "PartyFollow/CombatPartySwitchTypes.h"
#include "Subsystems/RPGWorldSubsystem.h"
#include "RPGAISubsystem.generated.h"

class ABaseCharacter;
class ACharacter;
class AFollowLocationTracker;
class ARPGPlayerController;
class UCapsuleComponent;
class UMeshComponent;
class UPartyCollaborationComponent;
struct FCombatParticipationInfo;
struct FDownedPartySwitch;

/**
 * 
 */
UCLASS(Blueprintable)
class RPGAI_API URPGAISubsystem : public URPGWorldSubsystem
{
	GENERATED_BODY()
	
protected: // Subsystem Interface
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void OnWorldBeginPlay(UWorld& InWorld) override;
	virtual void Deinitialize() override;

public:
	/** Applies the capsule pair owned by a running follow state. A null player releases its current pair. */
	bool SetFollowPlayerPassage(UPartyCollaborationComponent& Follow, ACharacter* Player);

	UFUNCTION(BlueprintNativeEvent, Category = "Combat Party Switch")
	void PresentCombatPartySwitchPhase(ARPGPlayerController* Controller, const FCombatPartySwitchContext& Context);

	UFUNCTION(BlueprintNativeEvent, Category = "Combat Party Switch")
	void PresentCombatPartySwitchOpacity(ARPGPlayerController* Controller, const FCombatPartySwitchContext& Context, float Opacity);

	UFUNCTION(BlueprintNativeEvent, Category = "Combat Party Switch")
	void PresentCombatPartySwitchFinished(ARPGPlayerController* Controller, const FCombatPartySwitchContext& Context, ECombatPartySwitchResult Result);

public:
	// Game-time seconds between a completed normal combat switch and the next normal request.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Combat Party Switch", meta=(ClampMin="0.0", Units="s"))
	float NormalSwitchCooldown = 1.0f;

public: // Follow
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Follow Location")
	TSubclassOf<AFollowLocationTracker> FollowLocationTrackerClass;

	UPROPERTY(BlueprintReadOnly, Category = "Follow Location")
	TWeakObjectPtr<AFollowLocationTracker> FollowLocationTracker = nullptr;

protected:
	// Called when the controlled character changes
	UFUNCTION()
	void OnControlledCharacterChanged(const ABaseCharacter* NewCharacter, const ABaseCharacter* OldCharacter);

	/** Assigns leader/follower roles and optionally holds nearby followers until the leader moves. */
	void ConfigurePartyFollow(const ABaseCharacter* LeaderCharacter, bool bWaitForFormationActivation);

private:
	friend class UPartyCollaborationComponent;
	bool HasCombatPartySwitch(ARPGPlayerController& Controller) const;
	bool IsNormalSwitchOnCooldown(ARPGPlayerController& Controller) const;
	void StartNormalSwitchCooldown(ARPGPlayerController& Controller);
	void ClaimCombatPartySwitch(ARPGPlayerController& Controller, UPartyCollaborationComponent& Owner, FGuid RequestId);
	void ReleaseCombatPartySwitch(TWeakObjectPtr<ARPGPlayerController> Controller, const UPartyCollaborationComponent& Owner, FGuid RequestId);
	void OnPartyMemberDeathRequested(AActor* Actor, FGuid DeathId, const FCombatParticipationInfo& Participation);
	void OnPartyMemberReviveCompleted(AActor* Actor);
	void QueueDownedPartySwitch(float Delay = 0.0f);
	void AdvanceDownedPartySwitch();
	void CancelDownedPartySwitch();
	void CancelDownedSwitchAfterOtherPossession(const ABaseCharacter* NewCharacter);
	void CommitDownedPartySwitchInPlace(const TSharedPtr<FDownedPartySwitch>& Request, const FRotator& Rotation);
	bool TryCommitDownedPartySwitch(ARPGPlayerController& Controller, ABaseCharacter& Source, ABaseCharacter& Target, FGuid DeathId, const FRotator& Rotation);
	void HandleDownedCombatSwitchFinished(const FCombatPartySwitchContext& Context);
	void RestoreDownedSwitchMeshes(FGuid RequestId);

private:
	struct FCombatPartySwitchSlot
	{
		TWeakObjectPtr<UPartyCollaborationComponent> Owner;
		FGuid RequestId;
	};

	TMap<TWeakObjectPtr<ARPGPlayerController>, FCombatPartySwitchSlot> CombatPartySwitches;
	TMap<TWeakObjectPtr<ARPGPlayerController>, double> NormalSwitchCooldownEnds;
	TSharedPtr<FDownedPartySwitch> DownedPartySwitch;
	FTimerHandle DownedPartySwitchTimer;
	TMap<FGuid, TArray<TWeakObjectPtr<UMeshComponent>>> HiddenDownedSwitchMeshes;

private:
	struct FPlayerPassagePair
	{
		bool Matches(const UCapsuleComponent* First, const UCapsuleComponent* Second) const;
		void Restore() const;

		TWeakObjectPtr<UCapsuleComponent> FirstCapsule;
		TWeakObjectPtr<UCapsuleComponent> SecondCapsule;
		TWeakObjectPtr<UPartyCollaborationComponent> Follow;
		bool bOwnsFirstIgnore = false;
		bool bOwnsSecondIgnore = false;
	};

private:
	void RestoreSeparatedPlayerPassagePairs();

private:
	TArray<FPlayerPassagePair> PlayerPassagePairs;
	FTimerHandle PlayerPassageRestoreTimer;
};
