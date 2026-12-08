// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "AbilitySystemComponent.h"
#include "DataTypes/RPGId.h"
#include "Abilities/AbilityDataTypes.h"
#include "Abilities/AbilitySelectionTypes.h"
#include "Abilities/AbilityPreparationTypes.h"
#include "Engine/StreamableManager.h"
#include "Input/NativeInputTags.h"
#include "Input/TaggedInputEvent.h"
#include "RPGAbilitySystemComponent.generated.h"

class URPGGameplayAbility;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnLearnedAbility, const FAbilityData&, AbilityData);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnLearnedAbilities, const TArray<FAbilityData>&, LearnedAbilities);

enum class EInputRouteResult : uint8
{
	PassThrough,
	Consumed,
	Blocked
};

DECLARE_DELEGATE_RetVal_OneParam(EInputRouteResult, FInputTagListener, const FGameplayTag&);
DECLARE_DELEGATE_RetVal_OneParam(EInputRouteResult, FTaggedInputEventListener, const FTaggedInputEvent&);

/**
 * Extends GAS with RPG ability assets, loadouts, and tagged input.
 */
UCLASS(ClassGroup=(AbilitySystem), meta=(BlueprintSpawnableComponent))
class RPGCORE_API URPGAbilitySystemComponent : public UAbilitySystemComponent
{
	GENERATED_BODY()
	
public:
	URPGAbilitySystemComponent(const FObjectInitializer& ObjectInitializer);
	virtual void InitAbilityActorInfo(AActor* InOwnerActor, AActor* InAvatarActor) override;
	virtual void ClearActorInfo() override;
	uint32 GetActorInfoGeneration() const { return ActorInfoGeneration; }
private:
	uint32 ActorInfoGeneration = 0;

public:
	UFUNCTION(BlueprintCallable, Category = "Ability|Input")
	virtual void AbilityInputTagPressed(const FGameplayTag& InputTag);

	UFUNCTION(BlueprintCallable, Category = "Ability|Input")
	virtual void AbilityInputTagReleased(const FGameplayTag& InputTag);
	// Enhanced Input Canceled ends this press without treating it as a fresh gameplay input.
	UFUNCTION(BlueprintCallable, Category="Ability|Input")
	void AbilityInputTagCancelled(const FGameplayTag& InputTag);
	UFUNCTION(BlueprintCallable, Category="Ability|Input")
	void CancelGameplayInput();

	// Cancels every local source during input flush, avatar replacement or component shutdown.
	void CancelAllInputEvents();
	void CancelInputEvents(FGuid SourceID);

public:
	// Returns the owning ABaseCharacter of this Ability System Component
	UFUNCTION(BlueprintCallable, Category = "Character")
	class ABaseCharacter* GetBaseCharacterOwner() const;

	// Get all learned abilities
	UFUNCTION(BlueprintCallable, Category = "Ability")
	const TMap<FRPGId, FAbilityData>& GetLearnedAbilities() const { return LearnedAbilities; }
	const TMap<FGameplayTag, FRPGId>& GetEquippedAbilities() const { return EquippedAbilities; }

	// Learns an ability by ID. Character restrictions require a matching character owner.
	UFUNCTION(BlueprintCallable, Category = "Ability")
	virtual void LearnAbility(const FAbilityData& AbilityData);
	virtual void LearnAbility(const FAbilityData& AbilityData, TFunction<void(const FAbilityData&)> OnLearnedCallback);

	// Learns multiple abilities using the same eligibility rules as LearnAbility.
	UFUNCTION(BlueprintCallable, Category = "Ability")
	virtual void LearnAbilities(const TArray<FAbilityData>& AbilitiesData);
	virtual void LearnAbilities(const TArray<FAbilityData>& AbilitiesData, TFunction<void(const TArray<FAbilityData>&)> OnLearnedCallback);

	// Unlearns an ability for the character using the provided AbilityId
	UFUNCTION(BlueprintCallable, Category = "Ability")
	virtual void UnlearnAbility(UPARAM(meta=(IdType = "Ability")) const FRPGId& AbilityId);

	// Unlearns mutable abilities while retaining permanent innate grants
	UFUNCTION(BlueprintCallable, Category = "Ability")
	virtual void UnlearnAllAbilities();

	// Checks if the character has learned the ability with the provided AbilityId
	UFUNCTION(BlueprintCallable, Category = "Ability")
	virtual bool HasLearnedAbility(const FRPGId& AbilityId) const;

	UFUNCTION(BlueprintCallable, Category = "Ability")
	virtual bool HasLearnedAbilityWithTags(const FGameplayTagContainer& AbilityTags) const;

	UFUNCTION(BlueprintCallable, Category = "Ability")
	virtual bool TryActivateAbilityById(FRPGId AbilityId, bool bAllowRemoteActivation = true);

	// Authority-only activation with a resolved target delivered before costs and effects.
	bool TryActivateAbilityWithTarget(FRPGId AbilityId, const FAbilityTargetContext& Target, FGuid RequestId = FGuid());

	UFUNCTION(BlueprintCallable, Category = "Ability")
	virtual void EquipAbilityById(FRPGId AbilityId, UPARAM(meta=(Categories = "Input")) const FGameplayTag& InputTag);

	UFUNCTION(BlueprintCallable, Category = "Ability")
	virtual void UnequipAbilityByInputId(UPARAM(meta=(Categories = "Input")) const FGameplayTag& InputTag);

	EAbilitySlotResult GetAbilitySlotEligibility(FRPGId AbilityId) const;
	EAbilitySlotResult TryEquipAbilityById(FRPGId AbilityId, const FGameplayTag& InputTag);
	EAbilitySlotResult TryUnequipAbilityByInputId(const FGameplayTag& InputTag);

public:
	// Copies current candidates without learning, loading, equipping, or activating abilities.
	UFUNCTION(BlueprintPure, Category = "Ability|Selection")
	TArray<FAbilitySelectionCandidate> GetAbilitySelectionCandidates(EAbilitySelectionSource Source = EAbilitySelectionSource::Equipped) const;

public:
	// Eligibility only; activation costs, cooldowns, and target checks are evaluated separately.
	UFUNCTION(BlueprintPure, Category = "Ability|Query")
	bool CanEquipAbilityById(UPARAM(meta=(IdType="Ability")) FRPGId AbilityId) const;

	UFUNCTION(BlueprintPure, Category = "Ability|Query")
	bool CanUseAbilityByAI(UPARAM(meta=(IdType="Ability")) FRPGId AbilityId) const;

public:
	// Copies a learned record only while its granted GAS spec still exists. Failure resets OutAbilityData.
	UFUNCTION(BlueprintPure, Category = "Ability|Query")
	bool FindAbilityDataById(UPARAM(meta=(IdType = "Ability")) FRPGId AbilityId, FAbilityData& OutAbilityData) const;

	// Returns existing RPG instances of the learned spec, never its CDO. This does not create or activate instances.
	UFUNCTION(BlueprintPure, Category = "Ability|Query")
	TArray<URPGGameplayAbility*> GetAbilityInstancesById(UPARAM(meta=(IdType = "Ability")) FRPGId AbilityId, bool bOnlyActive = false) const;

	// Uses GAS spec state, so active non-instanced abilities are also supported.
	UFUNCTION(BlueprintPure, Category = "Ability|Query")
	bool IsAbilityActiveById(UPARAM(meta=(IdType = "Ability")) FRPGId AbilityId) const;
public:
	UFUNCTION(BlueprintPure, Category = "Ability|Query")
	bool IsInnateAbilityById(UPARAM(meta=(IdType="Ability")) FRPGId AbilityId) const;

	// Changes only mutable learned abilities. Innate levels come from the character definition.
	UFUNCTION(BlueprintCallable, Category = "Ability")
	bool SetAbilityLevelById(UPARAM(meta=(IdType="Ability")) FRPGId AbilityId, int32 Level);

private:
	friend class ABaseCharacter;
	void ResetAbilitiesForCharacterData();
	void UpdateAbilitySlot(const FGameplayTag& InputTag, FRPGId AbilityId);

protected:
	void OnLearnedAbility(class UAbilityAsset* AbilityAsset, const FAbilityData& AbilityData);

public:
	UPROPERTY(BlueprintAssignable, Category = "Ability")
	FOnLearnedAbility OnLearnedAbilityDelegate;

	UPROPERTY(BlueprintAssignable, Category = "Ability")
	FOnLearnedAbilities OnLearnedAbilitiesDelegate;

private:
	// The state of an ability being learned asynchronously
	enum class EAbilityLearnState : uint8
	{
		Pending,
		Learned,
		Failed,
	};

	// Record for an ability that is being learned asynchronously
	struct FAbilityLearnRecord
	{
		FAbilityData AbilityData;

		TSharedPtr<FStreamableHandle> Handle = nullptr;

		EAbilityLearnState LearnState = EAbilityLearnState::Pending;

		FAbilityLearnRecord(const FAbilityData& InAbilityData, const TSharedPtr<FStreamableHandle>& Handle)
			: AbilityData(InAbilityData), Handle(Handle), LearnState(EAbilityLearnState::Pending)
		{
		}
	};

	uint32 AbilityLearnGeneration = 0;

	// The abilities that are currently being learned asynchronously
	TMap<FRPGId, FAbilityLearnRecord> PendingLearnedAbilities;

public:
	FDelegateHandle RegisterInputTagListener(UObject* Owner, FInputTagListener Listener, int32 Priority = 0);

	void UnregisterInputTagListener(FDelegateHandle Handle);

	// Legacy one-shot pulse. Stateful callers must pair RouteInputEvent Pressed with Released or Cancelled.
	EInputRouteResult RouteInputTag(const FGameplayTag& InputTag);
	FDelegateHandle RegisterInputEventListener(UObject* Owner, FTaggedInputEventListener Listener, int32 Priority = 0);
	void UnregisterInputEventListener(FDelegateHandle Handle) { UnregisterInputTagListener(Handle); }
	// External sources route to listeners only; this interface never activates a fallback gameplay ability.
	EInputRouteResult RouteInputEvent(const FTaggedInputEvent& Event);

private:
	struct FInputTagListenerEntry
	{
		FDelegateHandle Handle;

		TWeakObjectPtr<UObject> Owner;

		int32 Priority = 0;

		FInputTagListener Listener;
		FTaggedInputEventListener EventListener;
	};

	TArray<FInputTagListenerEntry> InputTagListeners;
	struct FActiveTaggedInput
	{
		FTaggedInputEvent Press;
		TArray<FDelegateHandle> Recipients;
		EInputRouteResult Result = EInputRouteResult::Blocked;
		FGameplayAbilitySpecHandle GameplaySpec;
		TWeakObjectPtr<UGameplayAbility> GameplayAbility;
	};
	TMap<FGuid, FActiveTaggedInput> ActiveInputEvents;
	TMap<FGameplayTag, FGuid> GameplayInputPresses;
	TSet<FGuid> CancellingInputSources;
	FGuid GameplayInputSource = FGuid::NewGuid();
	FGuid ApplyingGameplayPressID;
	bool bCancellingInputEvents = false;

private:
	void ApplyGameplayInput(FGuid PressID);
	void ReleaseGameplayInput(const FActiveTaggedInput& Input);
	void EndGameplayInput(const FGameplayTag& Tag, ETaggedInputPhase Phase);

protected:
	virtual void NotifyAbilityActivated(FGameplayAbilitySpecHandle Handle, UGameplayAbility* Ability) override;
	virtual void NotifyAbilityEnded(FGameplayAbilitySpecHandle Handle, UGameplayAbility* Ability, bool bWasCancelled) override;
	virtual void EndPlay(EEndPlayReason::Type EndPlayReason) override;

private:
	friend class URPGGameplayAbility;
	FGameplayTag ConsumeActivationInputTag(FGameplayAbilitySpecHandle Handle);

private:
	struct FInputActivationContext
	{
		FGameplayAbilitySpecHandle Spec;
		FGameplayTag InputTag;
	};

	// Scoped to one input-driven TryActivateAbility call and consumed once by PreActivate.
	FInputActivationContext PendingInputActivation;


protected:
	virtual UGameplayAbility* CreateNewInstanceOfAbility(FGameplayAbilitySpec& Spec, const UGameplayAbility* Ability) override;

protected:
	// The map of learned abilities, keyed by their unique FRPGId
	UPROPERTY(BlueprintReadOnly, Category = "Ability")
	TMap<FRPGId, FAbilityData> LearnedAbilities;

	// The map of currently equipped abilities, keyed by their input ID (e.g. 0 for primary action, 1 for secondary action, etc.)
	UPROPERTY(BlueprintReadOnly, Category = "Ability")
	TMap<FGameplayTag, FRPGId> EquippedAbilities;

};
