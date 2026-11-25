// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "Abilities/AbilityTargetResolver.h"
#include "Abilities/RPGGameplayAbility.h"
#include "Abilities/AnimNotify_TriggerEffect.h"
#include "Engine/World.h"
#include "TimerManager.h"
#include "ResolverLifecycleTestTypes.generated.h"

/** Simulates a Blueprint resolver that owns a repeating hit check and its End event. */
UCLASS()
class UResolverLifecycleProbe : public UAbilityTargetResolver
{
	GENERATED_BODY()
public:
	virtual void ProcessEvent(UFunction* Function, void* Params) override
	{
		if (Function->GetFName() == TEXT("StartResolveTargetsEvent"))
		{
			++StartCount;
			GetWorld()->GetTimerManager().SetTimer(Timer, this, &UResolverLifecycleProbe::Emit, 0.01f, true);
			Emit();
			return;
		}
		if (Function->GetFName() == TEXT("EndResolveTargetsEvent"))
		{
			++EndCount;
			// Deliberately emit during cleanup. The GA must unsubscribe first.
			Emit();
			return;
		}
		Super::ProcessEvent(Function, Params);
	}
	UFUNCTION()
	void Emit() { ++SampleCount; OnTargetResolved.Broadcast(this, FGameplayAbilityTargetDataHandle()); }
	UFUNCTION()
	void Observe(UAbilityTargetResolver* Resolver, const FGameplayAbilityTargetDataHandle& Data) { ++ObserverCount; }
public:
	FTimerHandle Timer;
	int32 StartCount = 0;
	int32 EndCount = 0;
	int32 SampleCount = 0;
	int32 ObserverCount = 0;
};

UCLASS()
class UResolverLifecycleAbility : public URPGGameplayAbility
{
	GENERATED_BODY()
public:
	UResolverLifecycleAbility(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
	{
		NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerOnly;
		bCanMoveWhileCasting = true;
	}
	void SetSpecs(const TArray<FAbilityEffectSpec>& Specs) { EffectSpecs = Specs; }
	void Finish(bool bCancel = false)
	{
		EndAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), GetCurrentActivationInfo(), false, bCancel);
	}
	void SendNotifyEnd(UAnimNotifyState_TriggerEffect* Notify)
	{
		FGameplayEventData Data;
		Data.OptionalObject = Notify;
		OnEndEventReceived(Data);
	}
protected:
	virtual void ApplyEffectToTarget(int32 Index, FAbilityEffectSpec& Spec, const FGameplayAbilityTargetDataHandle& Data) const override
	{
		++ApplyCount;
	}
public:
	mutable int32 ApplyCount = 0;
};
