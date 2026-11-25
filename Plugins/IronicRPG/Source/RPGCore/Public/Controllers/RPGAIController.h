// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "GameplayTagContainer.h"
#include "Controllers/EngagementSelectionContext.h"
#include "Abilities/AbilityPreparationTypes.h"
#include "Characters/CharacterStateTreeConfig.h"
#include "RPGAIController.generated.h"

class ABaseCharacter;
class UAbilitySystemComponent;
class UCombatComponent;
class UStateTreeAIComponent;
struct FAIStimulus;
struct FPerceivedActorStateSubscriptions;
struct FStreamableHandle;
class UCharacterAsset;

DECLARE_MULTICAST_DELEGATE(FOnEngagementTargetChanged);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnStoryModeRequestedChanged, bool, bRequested);

/** StateTree AI controller used by RPG characters. */
UCLASS()
class RPGCORE_API ARPGAIController : public AAIController
{
	GENERATED_BODY()

public:
	ARPGAIController(const FObjectInitializer& ObjectInitializer);
	virtual void BeginPlay() override;
	virtual void OnPossess(APawn* InPawn) override;
	virtual void OnUnPossess() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual FPathFollowingRequestResult MoveTo(const FAIMoveRequest& MoveRequest, FNavPathSharedPtr* OutPath = nullptr) override;
	virtual FAIRequestID RequestMove(const FAIMoveRequest& MoveRequest, FNavPathSharedPtr Path) override;

	/** Starts only after character initialization and Character bundle loading have completed. */
	UFUNCTION(BlueprintCallable, Category = "AI|StateTree")
	bool StartCharacterStateTree();

	// Each source owns its request. The StateTree can decide how to react to the resulting fact.
	bool SetStoryModeRequest(FGuid RequestId, bool bRequested);

	UFUNCTION(BlueprintPure, Category="AI|StateTree")
	bool IsStoryModeRequested() const { return !StoryModeRequests.IsEmpty(); }

	/** Returns the last confirmed Sight position of the lost engagement target while the clue is fresh. */
	UFUNCTION(BlueprintPure, Category = "AI|Perception")
	bool TryGetFreshLastSeenLocation(FVector& OutLocation) const;

public: // Selection policy
	/** Pure policy. Returning null rejects selection; it never falls back to the default policy. */
	UFUNCTION(BlueprintNativeEvent, BlueprintPure, Category = "AI|Target Selection")
	AActor* SelectEngagementTarget(const FEngagementSelectionContext& Context) const;
	virtual AActor* SelectEngagementTarget_Implementation(const FEngagementSelectionContext& Context) const;

	// Selects only this activation target; the caller validates candidate membership and skill eligibility.
	UFUNCTION(BlueprintNativeEvent, BlueprintPure, Category="AI|Ability")
	FAbilityTargetContext SelectAbilityTarget(const FAbilityTargetSelectionContext& Context) const;
	virtual FAbilityTargetContext SelectAbilityTarget_Implementation(const FAbilityTargetSelectionContext& Context) const;

	/** Rebuilds facts and evaluates selection after an external clue or preference changes. */
	UFUNCTION(BlueprintCallable, Category = "AI|Target Selection")
	void RefreshEngagementTarget();

public: // Selection notifications
	/** Native fact notification, emitted after committing a different engagement target. */
	FOnEngagementTargetChanged OnEngagementTargetChanged;

public:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AI|StateTree")
	TObjectPtr<UStateTreeAIComponent> StateTreeComponent;

	UPROPERTY(BlueprintAssignable, Category="AI|StateTree")
	FOnStoryModeRequestedChanged OnStoryModeRequestedChanged;

	/** Living hostile characters currently perceived by Sight, ordered by first sighting while continuously visible. */
	UPROPERTY(Transient, BlueprintReadOnly, Category = "AI|Perception")
	TArray<TObjectPtr<AActor>> VisibleHostileActors;

	/** Validated policy selection from VisibleHostileActors. Null means the policy selected no target. */
	UPROPERTY(Transient, BlueprintReadOnly, Category = "AI|Perception")
	TObjectPtr<AActor> CurrentEngagementTarget;

	/** How long the last confirmed position remains useful after the engagement target loses Sight. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AI|Perception", meta=(ClampMin="0.0"))
	float LastSeenLocationMaxAge = 5.0f;

private:
	friend class FStateTreeAIPerceptionSelection;
	friend class FEngagementSelectionPolicyTest;
	friend struct FPerceivedActorStateSubscriptions;
	void HandlePerceivedActorStateChanged();
	FEngagementSelectionContext BuildEngagementSelectionContext() const;
	void HandleCharacterInitialized(ABaseCharacter* ControlledCharacter);
	void HandleCharacterInitializing(ABaseCharacter* ControlledCharacter);
	void StopCharacterStateTree();
	void NotifyStoryModeRequestedChanged();
	void CancelStateTreeLoad();
	bool StartLoadedCharacterStateTree(uint32 Generation, const UCharacterAsset* ExpectedAsset);
	void HandleTagsChanged(const FGameplayTag Tag, int32 NewCount);

	void HandleCombatStateChanged(bool bInCombat);
	void RefreshVisibleHostiles(AActor* UpdatedActor = nullptr, const AActor* ExcludedActor = nullptr);
	void SetEngagementTarget(AActor* Target);
	void CaptureLostSightLocation(AActor* Actor);
	void ClearLastSeenLocation();

	UFUNCTION()
	virtual void OnTargetDetected(AActor* Actor, FAIStimulus Stimulus);

	UFUNCTION()
	void OnEngagementTargetEndPlay(AActor* Actor, EEndPlayReason::Type EndPlayReason);

	virtual void ConfigurePerceptionSystem();

private:
	UPROPERTY(Transient)
	FCharacterStateTreeConfig PendingStateTreeConfig;
	TSharedPtr<FStreamableHandle> StateTreeLoadHandle;
	uint32 StateTreeLoadGeneration = 0;
	bool bStateTreeLoadPending = false;

	class UAISenseConfig_Sight* SightConfig;
	class UAISenseConfig_Hearing* HearingConfig;
	class UAISenseConfig_Damage* DamageConfig;
	TWeakObjectPtr<ABaseCharacter> BoundCharacter;
	TWeakObjectPtr<UAbilitySystemComponent> BoundAbilitySystem;
	TWeakObjectPtr<UCombatComponent> BoundCombatComponent;
	FDelegateHandle InitializedHandle;
	FDelegateHandle InitializingHandle;
	FDelegateHandle TagsHandle;
	FDelegateHandle CombatStateHandle;
	TSharedPtr<FPerceivedActorStateSubscriptions> PerceivedActorStates;
	bool bEvaluatingEngagementSelection = false;
	bool bStoppingCharacterControl = false;
	TSet<FGuid> StoryModeRequests;
	FTimerHandle StoryModePerceptionResume;
	TWeakObjectPtr<AActor> LastSeenSource;
	FVector LastSeenLocation = FVector::ZeroVector;
	double LastSeenTimeSeconds = -1.0;
};
