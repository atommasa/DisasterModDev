// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "Abilities/RPGGameplayAbility.h"
#include "Characters/BaseCharacter.h"
#include "Controllers/RPGAIController.h"
#include "Characters/Components/CharacterAbilitySystemComponent.h"
#include "AbilityUseTestTypes.generated.h"

UCLASS()
class UAbilityUseTestAbility : public URPGGameplayAbility
{
	GENERATED_BODY()
public:
	UAbilityUseTestAbility(const FObjectInitializer& Initializer) : Super(Initializer) { NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::ServerOnly; }
	virtual void ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
		const FGameplayAbilityActivationInfo Activation, const FGameplayEventData* Event) override
	{
		Super::ActivateAbility(Handle, Info, Activation, Event);
		if (!IsActive()) { return; }
		++Starts;
		TargetAtStart = GetActionTarget();
		if (bSynchronousEnd) { EndAbility(Handle, Info, Activation, false, false); }
	}
	virtual void CommitExecute(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* Info,
		const FGameplayAbilityActivationInfo Activation) override
	{
		++Commits;
		TargetAtCommit = GetActionTarget();
		Super::CommitExecute(Handle, Info, Activation);
		if (DuringCommit) { DuringCommit(); }
	}
	void Finish(bool bCancelled = false) { EndAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), GetCurrentActivationInfo(), false, bCancelled); }
public:
	int32 Starts = 0;
	int32 Commits = 0;
	bool bSynchronousEnd = false;
	TWeakObjectPtr<AActor> TargetAtCommit;
	TWeakObjectPtr<AActor> TargetAtStart;
	TFunction<void()> DuringCommit;
};

UCLASS()
class UAbilityUseTestASC : public URPGAbilitySystemComponent
{
	GENERATED_BODY()
public:
	FGameplayAbilitySpecHandle Grant(FRPGId Id, UAbilityAsset* Asset)
	{
		const auto Handle = GiveAbility(FGameplayAbilitySpec(UAbilityUseTestAbility::StaticClass(), 1, INDEX_NONE, Asset));
		FAbilityData Data;
		Data.AbilityId = Id;
		Data.AbilityAsset = Asset;
		Data.AbilitySpecHandle = Handle;
		LearnedAbilities.Add(Id, Data);
		return Handle;
	}
};

UCLASS()
class AAbilityUseTestCharacter : public ABaseCharacter
{
	GENERATED_BODY()
public:
	AAbilityUseTestCharacter(const FObjectInitializer& Initializer)
		: Super(Initializer.SetDefaultSubobjectClass<UAbilityUseTestASC>(TEXT("AbilitySystemComp"))) {}
};

UCLASS()
class AAbilityUseTestController : public ARPGAIController
{
	GENERATED_BODY()
public:
	virtual FAbilityTargetContext SelectAbilityTarget_Implementation(const FAbilityTargetSelectionContext& Context) const override
	{
		return Selection ? Selection(Context) : Super::SelectAbilityTarget_Implementation(Context);
	}
public:
	TFunction<FAbilityTargetContext(const FAbilityTargetSelectionContext&)> Selection;
};
