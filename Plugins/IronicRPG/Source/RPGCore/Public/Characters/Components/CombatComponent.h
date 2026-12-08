// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "NativeGameplayTags.h"
#include "GameplayAbilitySpecHandle.h"
#include "CombatComponent.generated.h"

class UAbilitySystemComponent;
class UAnimInstance;
class UCombatComponent;
struct FCombatTokenState;

/** An opaque reservation; copies cannot return the same allocation twice. */
USTRUCT(BlueprintType)
struct RPGCORE_API FAttackTokenHandle
{
	GENERATED_BODY()
	friend class UCombatComponent;
public:
	bool IsValid() const { return Pool.IsValid() && Id.IsValid(); }
private:
	UPROPERTY()
	TWeakObjectPtr<UCombatComponent> Pool;
	UPROPERTY()
	FGuid Id;
};

struct FAttributeEventContext;

DECLARE_MULTICAST_DELEGATE_OneParam(FOnCombatStateChanged, bool);
DECLARE_MULTICAST_DELEGATE(FOnCombatAvailabilityChanged);
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnDeathPresentationReady, FGuid /*RequestId*/, bool /*bPresented*/);

UCLASS( meta=(BlueprintSpawnableComponent) )
class RPGCORE_API UCombatComponent : public UActorComponent
{
	GENERATED_BODY()

public: // Combat state
	/** Enters combat on the authoritative character. Returns true only when the state changes. */
	UFUNCTION(BlueprintCallable, Category = "RPG|Combat")
	bool RequestEnterCombat();

	/** Leaves combat on the authoritative character. Returns true only when the state changes. */
	UFUNCTION(BlueprintCallable, Category = "RPG|Combat")
	bool RequestExitCombat();

	UFUNCTION(BlueprintPure, Category = "RPG|Combat")
	bool IsInCombat() const { return bInCombat; }

public: // Combat state
	FOnCombatStateChanged OnCombatStateChanged;

	/** A valid explicit exit also withdraws group membership when individual combat state was already false. */
	FOnCombatAvailabilityChanged OnCombatExitRequested;

private: // Combat state
	bool bInCombat = false;

public: // Attack tokens
	/** Pure preview only; the attacker must acquire again when committing to an attack action. */
	UFUNCTION(BlueprintPure, Category = "RPG|Combat|Tokens")
	bool CanAcquireAttackTokens(AActor* Target, int32 Cost = 1) const;

	/** Called on the attacker. All attackers of Target share its component's pool. */
	UFUNCTION(BlueprintCallable, Category = "RPG|Combat|Tokens")
	bool TryAcquireAttackTokens(AActor* Target, int32 Cost, FAttackTokenHandle& OutHandle);

	/** Releases a prepared reservation. An active owned ability keeps it until actual GAS end. */
	UFUNCTION(BlueprintCallable, Category = "RPG|Combat|Tokens")
	bool ReleaseAttackTokens(UPARAM(ref) FAttackTokenHandle& Handle);

	// Bind before activation, including abilities which end synchronously in ActivateAbility.
	bool BindAttackTokenToAbility(const FAttackTokenHandle& Handle, UAbilitySystemComponent& ASC, FGameplayAbilitySpecHandle SpecHandle);

	UFUNCTION(BlueprintPure, Category = "RPG|Combat|Tokens")
	int32 GetAvailableCombatTokens() const;

	UFUNCTION(BlueprintCallable, Category = "RPG|Combat", meta=(DeprecatedFunction, DeprecationMessage="Use TryAcquireAttackTokens."))
	bool ReserveCombatTokens(int32 Amount);

	UFUNCTION(BlueprintCallable, Category = "RPG|Combat", meta=(DeprecatedFunction, DeprecationMessage="Use ReleaseAttackTokens."))
	bool RetrunCombatTokens(int32 Amount);

protected: // Attack tokens
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AI|Attack Tokens", meta=(ClampMin="0"))
	int32 MaxCombatTokensAmount = 1;

	UPROPERTY(BlueprintReadOnly, Category = "AI|Attack Tokens")
	int32 CombatTokensAmount = 1;

protected:
	virtual void OnRegister() override;
	virtual void OnUnregister() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

private:
	bool ReleaseOwnedAttackToken(const FAttackTokenHandle& Handle, bool bForce);
	void ClearAttackTokens();
	void RefreshCombatTokens();
	UFUNCTION()
	void HandleTokenOwnerDestroyed(AActor* DestroyedActor);

private:
	TSharedPtr<FCombatTokenState> TokenState;

public: // Death handling
	UFUNCTION(BlueprintPure, Category = "Death")
	bool IsDeathRequested() const { return bDeathRequested; }

public: // Death handling
	FOnCombatAvailabilityChanged OnCombatAvailabilityChanged;
	FOnDeathPresentationReady OnDeathPresentationReady;

public:
	FGuid GetDeathPresentationId() const { return DeathPresentationId; }
	bool IsDeathPresentationPending() const { return DeathPresentationId.IsValid() && !bDeathPresentationReported; }
	FGuid ClaimDeathPresentation(FGameplayTag EventTag);
	void SetDeathPresentationMontage(FGuid RequestId, UAnimInstance& AnimInstance, int32 MontageInstanceId);
	void NotifyDeathPresentationMontage(UAnimInstance* AnimInstance, int32 MontageInstanceId);
	void FinishDeathPresentation(FGuid RequestId, bool bPresented);

public: // Death handling
	bool IsCharacterDown() const;
	void HoldDeathPosition(FGuid RequestId);
	void ReleaseDeathPositionIfAlive();

    UFUNCTION(BlueprintCallable, Category = "Death")
    void RequestDeath(const FAttributeEventContext& DeathEventContext);

    UFUNCTION(BlueprintCallable, Category = "Death")
    void FinishDeath();

    UFUNCTION(BlueprintPure, Category = "Death")
    bool IsCharacterDead() const;

public:
    // Set on a placed enemy when it can stream in independently of its Enemy Group.
    UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category="Enemy Encounter")
    FName PlacedEnemyEncounterId;

public: // Death handling

	UFUNCTION(BlueprintPure, Category = "Death")
    bool IsCharacterStateDying() const;

    UFUNCTION(BlueprintPure, Category = "Death")
    bool IsCharacterStateDead() const;

protected: // Death handling
    UPROPERTY(EditDefaultsOnly, Category = "Death|Tags")
    FGameplayTag DeadTag;

    UPROPERTY(EditDefaultsOnly, Category = "Death|Tags")
    FGameplayTag DyingTag;

    UPROPERTY(EditDefaultsOnly, Category = "Death|Events")
    FGameplayTag DeathEventTag;

private: // Death handling
    bool bDeathRequested = false;
	FGuid DeathPresentationId;
	FGuid DeathMovementLock;
	TWeakObjectPtr<UAnimInstance> DeathPresentationAnimInstance;
	int32 DeathPresentationMontageId = INDEX_NONE;
	bool bDeathPresentationClaimed = false;
	bool bDeathPresentationReported = false;

public: // Revive handling
	UFUNCTION(BlueprintCallable, Category = "Revive")
    void RequestRevive(const FAttributeEventContext& ReviveEventContext);

    UFUNCTION(BlueprintCallable, Category = "Revive")
    void FinishRevive();

    UFUNCTION(BlueprintPure, Category = "Revive")
	bool IsCharacterReviving() const;

protected: // Revive handling
    UPROPERTY(EditDefaultsOnly, Category = "Revive|Tags")
    FGameplayTag RevivingTag;

    UPROPERTY(EditDefaultsOnly, Category = "Revive|Events")
	FGameplayTag ReviveEventTag;

private: // Revive handling
	bool bReviveRequested = false;

public: // Post death hit reaction handling
    UFUNCTION(BlueprintCallable, Category = "Death|Post Death HitReaction")
    void InitializePostDeathHitReaction();

    UFUNCTION(BlueprintCallable, Category = "Death|Post Death HitReaction")
    void EndPostDeathHitReaction();

    UFUNCTION(BlueprintCallable, Category = "Death|Post Death HitReaction")
	bool CanReceivePostDeathHitReaction() const;

protected: // Post death hit reaction handling
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Death|Post Death HitReaction")
    bool bAllowPostDeathHitReaction = true;

    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Death|Post Death HitReaction", meta = (EditCondition = "bAllowPostDeathHitReaction"))
    int32 MaxPostDeathHitReactCount = 5;

private: // Post death hit reaction handling
	bool bPostDeathHitReactActive = false;
    // int32 PostDeathHitReactCount = 0;

public: // Combat facts
	/** Call only after an offensive ability has successfully started. A missed or untargeted attack can use null. */
	UFUNCTION(BlueprintCallable, Category = "RPG|Combat")
	bool ReportAttackStarted(AActor* IntendedTarget = nullptr);

public: // Damage handling
    void HandleDamage(const FAttributeEventContext& DamageEventContext);

public: // Hit reaction handling
    UFUNCTION(BlueprintCallable, Category = "Hit Reaction")
    void RequestHitReaction(const FAttributeEventContext& HitEventContext);

	UFUNCTION(BlueprintCallable, Category = "Hit Reaction")
    void FinishHitReaction();

    UFUNCTION(BlueprintPure, Category = "Hit Reaction")
    bool IsHitReactionRequested() const { return bHitReactionRequested; }

protected: // Hit reaction handling
    UPROPERTY(EditDefaultsOnly, Category = "Hit Reaction|Events")
	FGameplayTag HitReactionEventTag;

private:
	bool bHitReactionRequested = false;

};
