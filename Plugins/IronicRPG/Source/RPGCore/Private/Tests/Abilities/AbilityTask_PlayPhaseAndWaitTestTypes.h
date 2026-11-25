// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "Abilities/GameplayAbility.h"
#include "AbilityTask_PlayPhaseAndWaitTestTypes.generated.h"

/** Receives the same terminal delegates that Blueprint wires to End Ability. */
UCLASS()
class UPhaseWaitTestAbility : public UGameplayAbility
{
	GENERATED_BODY()
public:
	UPhaseWaitTestAbility()
	{
		InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
		NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerOnly;
		const FGameplayTag TestTag = FGameplayTag::RequestGameplayTag(TEXT("Test.IronicRPG.PhaseWait.Active"), false);
		if (TestTag.IsValid()) { ActivationOwnedTags.AddTag(TestTag); }
	}
	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override {}
	void Finish()
	{
		EndAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), GetCurrentActivationInfo(), false, false);
	}
	UFUNCTION()
	void ReceiveInterrupted(FGameplayTag InputTag) { ++InterruptedCount; Finish(); }
	UFUNCTION()
	void ReceiveCancelled(FGameplayTag InputTag) { ++CancelledCount; Finish(); }
	UFUNCTION()
	void ReceiveCompleted(FGameplayTag InputTag) { ++CompletedCount; Finish(); }
	UFUNCTION()
	void ReceiveComboTransition(FGameplayTag InputTag) { ++TransitionCount; TransitionAction(); }
public:
	TFunction<void()> TransitionAction = [] {};
	int32 InterruptedCount = 0;
	int32 CancelledCount = 0;
	int32 CompletedCount = 0;
	int32 TransitionCount = 0;
};
