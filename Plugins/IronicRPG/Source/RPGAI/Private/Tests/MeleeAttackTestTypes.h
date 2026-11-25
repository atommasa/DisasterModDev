// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "Characters/Components/CharacterAbilitySystemComponent.h"
#include "Abilities/GameplayAbility.h"
#include "Abilities/AbilityAsset.h"
#include "MeleeAttackTestTypes.generated.h"

/** Deterministic GAS ability used to verify the production task's activation/end contract. */
UCLASS()
class UMeleeAttackTestAbility : public UGameplayAbility
{
	GENERATED_BODY()
public:
	UMeleeAttackTestAbility()
	{
		InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
		NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerOnly;
	}
	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override
	{
		++ActivationCount;
		if (bFinishImmediately) { EndAbility(Handle, ActorInfo, ActivationInfo, false, bCancelImmediately); }
	}
	virtual bool CanActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayTagContainer* SourceTags, const FGameplayTagContainer* TargetTags, FGameplayTagContainer* RelevantTags) const override
	{
		return bAvailabilityAllowed && Super::CanActivateAbility(Handle, ActorInfo, SourceTags, TargetTags, RelevantTags);
	}
	void Finish(bool bCancelled = false)
	{
		EndAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), GetCurrentActivationInfo(), false, bCancelled);
	}
public:
	int32 ActivationCount = 0;
	bool bAvailabilityAllowed = true;
	bool bFinishImmediately = false;
	bool bCancelImmediately = false;
};

UCLASS()
class UMeleeAttackTestASC : public URPGAbilitySystemComponent
{
	GENERATED_BODY()
public:
	FGameplayAbilitySpecHandle GrantTestAbility(const FRPGId& Id)
	{
		const FGameplayAbilitySpecHandle Handle = GiveAbility(FGameplayAbilitySpec(UMeleeAttackTestAbility::StaticClass(), 1));
		FAbilityData Data;
		Data.AbilityId = Id;
		Data.AbilitySpecHandle = Handle;
		Data.AbilityAsset = NewObject<UAbilityAsset>(this);
		LearnedAbilities.Add(Id, Data);
		return Handle;
	}
	virtual bool TryActivateAbilityById(FRPGId Id, bool bAllowRemoteActivation = true) override
	{
		return !bRejectActivation && Super::TryActivateAbilityById(Id, bAllowRemoteActivation);
	}
public:
	bool bRejectActivation = false;
protected:
	virtual UGameplayAbility* CreateNewInstanceOfAbility(FGameplayAbilitySpec& Spec, const UGameplayAbility* Ability) override
	{
		return UAbilitySystemComponent::CreateNewInstanceOfAbility(Spec, Ability);
	}
};
