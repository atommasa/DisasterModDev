// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "Abilities/RPGGameplayAbility.h"
#include "Characters/BaseCharacter.h"
#include "AbilityQueryTestTypes.generated.h"

UCLASS()
class UAbilityQueryExecutionAbility : public URPGGameplayAbility
{
	GENERATED_BODY()
public:
	UAbilityQueryExecutionAbility(const FObjectInitializer& Initializer) : Super(Initializer)
	{
		InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerExecution;
		NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerOnly;
	}
	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData) override {}
	void Finish() { EndAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), GetCurrentActivationInfo(), false, false); }
};

UCLASS()
class UAbilityQueryActorAbility : public UAbilityQueryExecutionAbility
{
	GENERATED_BODY()
public:
	UAbilityQueryActorAbility(const FObjectInitializer& Initializer) : Super(Initializer)
	{
		InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
	}
};

// Reproduces the old tagged property layout without the new persistence flag.
USTRUCT()
struct FLegacyAbilityPolicyTestRecord
{
	GENERATED_BODY()
public:
	UPROPERTY()
	FRPGId AbilityId;
	UPROPERTY()
	int32 Level = 1;
	UPROPERTY()
	EAbilitySavePolicy AbilityGrantType = EAbilitySavePolicy::Default;
};

// Overrides the same native-event seam exposed to character Blueprints, without saving production assets.
UCLASS()
class AAbilitySelectionPolicyTestCharacter : public ABaseCharacter
{
	GENERATED_BODY()
public:
	AAbilitySelectionPolicyTestCharacter(const FObjectInitializer& Initializer) : Super(Initializer) {}
	virtual FRPGId SelectAbility_Implementation(const FAbilitySelectionContext& Context) const override
	{
		++PolicyCalls;
		LastContext = Context;
		if (OnSelect) { OnSelect(Context); }
		return bUseNativePolicy ? Super::SelectAbility_Implementation(Context) : SelectedId;
	}
public:
	mutable int32 PolicyCalls = 0;
	mutable FAbilitySelectionContext LastContext;
	FRPGId SelectedId;
	bool bUseNativePolicy = false;
	TFunction<void(const FAbilitySelectionContext&)> OnSelect;
};
