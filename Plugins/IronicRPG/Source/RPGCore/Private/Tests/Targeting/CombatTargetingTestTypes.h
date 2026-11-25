// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "Abilities/RPGGameplayAbility.h"
#include "Characters/BaseCharacter.h"
#include "Abilities/AbilityTargetResolver.h"
#include "Characters/Attributes/CombatAttributeSet.h"
#include "CombatTargetingTestTypes.generated.h"

UCLASS()
class UCombatTargetingTestAbility : public URPGGameplayAbility
{
	GENERATED_BODY()
public:
	UCombatTargetingTestAbility(const FObjectInitializer& Initializer) : Super(Initializer)
	{
		NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerOnly;
	}
	void Finish() { EndAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), GetCurrentActivationInfo(), false, true); }
	UAbilityTargetResolver* OpenHitWindow()
	{
		if (EffectSpecs.IsEmpty())
		{
			FAbilityEffectSpec Spec;
			Spec.TargetResolver = NewObject<UAbilityTargetResolver>(this);
			EffectSpecs.Add(Spec);
		}
		StartResolveTargetsForSpec(0);
		return EffectSpecs[0].TargetResolver;
	}
	virtual void CommitExecute(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo) override
	{
		++Commits;
		Super::CommitExecute(Handle, ActorInfo, ActivationInfo);
		if (DuringCommit) { DuringCommit(); }
	}
protected:
	virtual void ApplyEffectToTarget(int32 Index, FAbilityEffectSpec& Spec, const FGameplayAbilityTargetDataHandle& Data) const override
	{
		AppliedTargets += Data.Num();
		if (bApplyRealEffects) { Super::ApplyEffectToTarget(Index, Spec, Data); }
	}
public:
	bool bApplyRealEffects = false;
	int32 Commits = 0;
	mutable int32 AppliedTargets = 0;
	TFunction<void()> DuringCommit;
};

UCLASS()
class ACombatTargetingTestCharacter : public ABaseCharacter
{
	GENERATED_BODY()
public:
	ACombatTargetingTestCharacter(const FObjectInitializer& Initializer) : Super(Initializer) {}
	virtual FCombatTargetingContext BuildAbilityTargetingContext_Implementation() const override
	{
		return BuildContext ? BuildContext() : Super::BuildAbilityTargetingContext_Implementation();
	}
public:
	TFunction<FCombatTargetingContext()> BuildContext;
};

// An isolated instant health effect exercises the production GA and attribute damage path.
UCLASS()
class UCombatTargetingTestDamageEffect : public UGameplayEffect
{
	GENERATED_BODY()
public:
	UCombatTargetingTestDamageEffect(const FObjectInitializer& Initializer) : Super(Initializer)
	{
		DurationPolicy = EGameplayEffectDurationType::Instant;
		FGameplayModifierInfo Modifier;
		Modifier.Attribute = UCombatAttributeSet::GetHealthAttribute();
		Modifier.ModifierOp = EGameplayModOp::Additive;
		Modifier.ModifierMagnitude = FScalableFloat(-10.0f);
		Modifiers.Add(Modifier);
	}
};