// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "Abilities/AbilityDataTypes.h"
#include "Abilities/AbilityAsset.h"
#include "NativeGameplayTags.h"
#include "StructUtils/InstancedStruct.h"
#include "RPGGameplayAbility.generated.h"

class URPGAbilitySystemComponent;
class URPGCharacterMovementComponent;
class ABaseCharacter;
class UAbilityTask_AimAtActionTarget;
class UAbilityTask_ApproachActionTarget;
class UAbilityTask_MeleeContactWindow;
class UAbilityTask_PlayPhaseAndWait;

UE_DECLARE_GAMEPLAY_TAG_EXTERN(Ability_Cooldown)
UE_DECLARE_GAMEPLAY_TAG_EXTERN(Ability_Data_EffectSpecIndex)

/**
 * The RPGGameplayAbility class extends the UGameplayAbility to provide additional functionality specific to RPG abilities.
 */
UCLASS()
class RPGCORE_API URPGGameplayAbility : public UGameplayAbility
{
	GENERATED_BODY()

	friend class UAbilityAsset;

public:
	UFUNCTION(BlueprintPure, Category="Ability|Targeting")
	AActor* GetActionTarget() const { return ActionTarget.Get(); }

	// Matches the activation envelope even during the GAS activated callback, before ActivateAbility.
	bool IsActivationForRequest(FGuid RequestId) const;

	// Ends controller-owned assistance before AI preparation unwinds; preserves the activation and its target.
	void PrepareForPlayerControlHandoff(AController* NewController);

	bool IsActionTargetFromPlayerView() const { return bActionTargetFromPlayerView; }

	// PlayPhaseAndWait opens this automatically. Direct montage users may open it explicitly.
	UFUNCTION(BlueprintCallable, Category="Ability|Targeting")
	UAbilityTask_AimAtActionTarget* StartActionTargetAim();

	UFUNCTION(BlueprintCallable, Category="Ability|Targeting")
	void StopActionTargetAim();

	// Each PlayPhase may attempt one approach; repeated calls within that phase never refill the budget.
	UFUNCTION(BlueprintCallable, Category="Ability|Targeting")
	UAbilityTask_ApproachActionTarget* StartActionTargetApproach();

	UFUNCTION(BlueprintCallable, Category="Ability|Targeting")
	void StopActionTargetApproach();

	UAbilityTask_MeleeContactWindow* StartActionTargetContact();
	void StopActionTargetContact();

	UFUNCTION(BlueprintPure, Category="Ability|Targeting")
	FAbilityApproachStatus GetActionApproachStatus() const;

public:
	// Initializes the ability from an ability asset
	void InitAbilityFrom(const UAbilityAsset* InAbilityAsset);

	void PreLoadRequiredAnimations() const;

public:
	URPGGameplayAbility(const FObjectInitializer& ObjectInitializer);

	virtual void PreActivate(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, FOnGameplayAbilityEnded::FDelegate* OnGameplayAbilityEndedDelegate,
		const FGameplayEventData* TriggerEventData = nullptr) override;
	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override;
	virtual void EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled) override;

public:
	// 
	virtual const FGameplayTagContainer* GetCooldownTags() const override;

	// 
	virtual void ApplyCooldown(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo) const override;

	virtual UGameplayEffect* GetCooldownGameplayEffect() const override;

	virtual bool CheckCost(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, FGameplayTagContainer* OptionalRelevantTags) const override;

	virtual void ApplyCost(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo) const override;

	virtual UGameplayEffect* GetCostGameplayEffect() const override;

protected:
	virtual void ApplyCostEntries(UAbilitySystemComponent* ASC, UGameplayEffect* CostEffect, float Level) const;

	virtual void ApplyEffectToTarget(int32 EffectSpecIndex, FAbilityEffectSpec& EffectSpec, const FGameplayAbilityTargetDataHandle& TargetDataHandle) const;

	void StartResolveTargets(EEffectApplyPolicy ApplyPolicy, const FGameplayTag* EffectTagPtr = nullptr);
	void StartResolveTargetsForSpec(int32 EffectSpecIndex);
	void StopResolveTargets(UAbilityTargetResolver* Resolver);
	void StopAllTargetResolvers();

	UFUNCTION()
	virtual void OnStartEventReceived(FGameplayEventData Payload);

	UFUNCTION()
	virtual void OnEndEventReceived(FGameplayEventData Payload);

	UFUNCTION()
	virtual void OnTargetResolved(UAbilityTargetResolver* Resolver, const FGameplayAbilityTargetDataHandle& TargetDataHandle);

public:
	// The exact input tag that started this activation; combo input never overwrites it.
	// Non-input activations and ended abilities return an empty tag.
	UFUNCTION(BlueprintPure, Category = "Ability|Input")
	FGameplayTag GetActivationInputTag() const { return ActivationInputTag; }

public:
	// Returns the RPG ASC from this ability's actor info, including when the ASC owner differs from the avatar.
	UFUNCTION(BlueprintPure, Category = "Ability|Actor Info")
	URPGAbilitySystemComponent* GetRPGAbilitySystemComponentFromActorInfo() const;

	// Returns the avatar as a base character, or null when unavailable or of another type.
	UFUNCTION(BlueprintPure, Category = "Ability|Actor Info")
	ABaseCharacter* GetAvatarBaseCharacter() const;

public:
	UFUNCTION(BlueprintCallable, Category = "Ability")
	const UAbilityAsset* GetAbilityAsset() const { return AbilityAsset; }

	UFUNCTION(BlueprintCallable, Category = "Ability")
	FRPGId GetAbilityId() const { return AbilityAsset->GetId(); }

	UFUNCTION(BlueprintCallable, Category = "Animations")
	int32 GetRequiredMontageCount() const { return RequiredMontageCount; }

protected:
	// The unique identifier for this ability
	UPROPERTY(BlueprintReadOnly, Category = "Ability")
	TObjectPtr<const UAbilityAsset> AbilityAsset = nullptr;

	// The number of required animation montages for this ability
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Animations", meta=(ClampMin = 0))
	int32 RequiredMontageCount;

	UPROPERTY(BlueprintReadOnly, Category = "Ability")
	TArray<FAbilityEffectSpec> EffectSpecs;
	
	// The ability cost specification loaded from the asset
	UPROPERTY(BlueprintReadOnly, Category = "Cost")
	FAbilityCostSpec AbilityCostSpec;

	// Whether the ability allows movement while casting (loaded from asset)
	UPROPERTY(BlueprintReadOnly, Category = "Ability")
	bool bCanMoveWhileCasting = false;
	
	UPROPERTY(BlueprintReadOnly, Category = "Ability")
	mutable TObjectPtr<UGameplayEffect> CooldownGameplayEffect = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "Ability")
	mutable TObjectPtr<UGameplayEffect> CostGameplayEffect = nullptr;

	mutable bool bHasApplyCostEntries = false;
	bool bDidStartActivation = false;
	TSet<int32> NotificationReceivedSpecIndices;

	// Only resolvers started by this activation may deliver effects to this GA.
	UPROPERTY(Transient)
	TSet<TObjectPtr<UAbilityTargetResolver>> ActiveTargetResolvers;

	bool bIsEndingRPGAbility = false;
	bool bAllowEndingTargetResolution = false;

private:
	UPROPERTY(Transient)
	FGameplayTag ActivationInputTag;

private:
	friend class UAbilityTask_PlayPhaseAndWait;
	void BeginActionTargetingPhase(UAbilityTask_PlayPhaseAndWait* Phase);
	bool AcquireActionTarget();
	bool IsActionTargetCurrent() const;
private:
	TWeakObjectPtr<AActor> ActionTarget;
	TWeakObjectPtr<ABaseCharacter> ActionSource;
	TWeakObjectPtr<AController> ActionController;
	FVector ActionDirection = FVector::ForwardVector;
	bool bActionTargetFromPlayerView = false;
	bool bHasRequestedActionTarget = false;
	bool bRequestedNoExternalTarget = false;
	uint32 ActionActorInfoGeneration = 0;
	UPROPERTY(Transient)
	TObjectPtr<UAbilityTask_AimAtActionTarget> ActionAimTask = nullptr;
	UPROPERTY(Transient)
	TObjectPtr<UAbilityTask_ApproachActionTarget> ActionApproachTask = nullptr;
	UPROPERTY(Transient)
	TObjectPtr<UAbilityTask_MeleeContactWindow> ActionContactTask = nullptr;
	bool bContactAttempted = false;
	bool bApproachAttempted = false;
	TWeakObjectPtr<UAbilityTask_PlayPhaseAndWait> ActionTargetingPhase;
	TMap<TWeakObjectPtr<UAbilityTargetResolver>, TSet<TWeakObjectPtr<AActor>>> WindowHitActors;

	// Keep the acquisition target stable even if GAS replaces its avatar before ability end.
	// Keep the acquisition target stable even if GAS replaces its avatar before ability end.
	TWeakObjectPtr<URPGCharacterMovementComponent> CastingMovementComponent;
	FGuid CastingMovementLockHandle;
	uint64 RPGActivationSerial = 0;
	TWeakObjectPtr<class UCombatComponent> DeathPresentationSource;
	FGuid DeathPresentationRequestId;

};
