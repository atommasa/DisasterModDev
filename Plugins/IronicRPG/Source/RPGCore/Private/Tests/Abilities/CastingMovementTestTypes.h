// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "Abilities/RPGGameplayAbility.h"
#include "Characters/BaseCharacter.h"
#include "CastingMovementTestTypes.generated.h"

UCLASS()
class UCastingMovementTestAbility : public URPGGameplayAbility
{
	GENERATED_BODY()
public:
	UCastingMovementTestAbility(const FObjectInitializer& Initializer) : Super(Initializer)
	{
		NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerOnly;
	}
	void Finish(bool bCancelled = false)
	{
		EndAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), GetCurrentActivationInfo(), false, bCancelled);
	}
	void SetAllowsMovement(bool bAllow) { bCanMoveWhileCasting = bAllow; }
	void BeginAbilityScopeLock() { IncrementListLock(); }
	void EndAbilityScopeLock() { DecrementListLock(); }
	int32 GetRunningTaskCount() const { return ActiveTasks.Num(); }
	virtual void CommitExecute(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo) override
	{
		Super::CommitExecute(Handle, ActorInfo, ActivationInfo);
		if (bEndDuringCommit) { Finish(true); }
	}
	virtual bool CommitCheck(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
		const FGameplayAbilityActivationInfo ActivationInfo, FGameplayTagContainer* OptionalRelevantTags) override
	{
		return !bFailCommit && Super::CommitCheck(Handle, ActorInfo, ActivationInfo, OptionalRelevantTags);
	}
public:
	bool bFailCommit = false;
	bool bEndDuringCommit = false;
};

UCLASS()
class ACastingMovementTestCharacter : public ABaseCharacter
{
	GENERATED_BODY()
public:
	ACastingMovementTestCharacter(const FObjectInitializer& Initializer) : Super(Initializer) {}
	virtual void OnMovementModeChanged(EMovementMode PreviousMovementMode, uint8 PreviousCustomMode = 0) override
	{
		Super::OnMovementModeChanged(PreviousMovementMode, PreviousCustomMode);
		if (OnModeChanged) { OnModeChanged(); }
	}
public:
	TFunction<void()> OnModeChanged;
};
