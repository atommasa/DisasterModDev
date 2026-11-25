// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "StateTree/StateTreeExecuteAbilityTask.h"
#include "StateTree/AbilityPreparation.h"
#include "UObject/GCObject.h"
#include "UObject/StrongObjectPtr.h"
#include "Abilities/AbilityAsset.h"

/** Independent request storage; callbacks never borrow movable StateTree instance memory. */
struct FAbilityUseExecution : FGCObject
{
	virtual ~FAbilityUseExecution() override { Cancel(); }
	EStateTreeRunStatus Begin(AAIController* Controller, FRPGId AbilityId, const FAbilityTargetContext& Target);
	EStateTreeRunStatus Tick(float DeltaTime);
	void Cancel();
	EAbilityUseFailure GetFailure() const;
	bool IsRequestCurrent() const;
	virtual void AddReferencedObjects(FReferenceCollector& Collector) override;
	virtual FString GetReferencerName() const override { return TEXT("FAbilityUseExecution"); }
public:
	FStateTreeMeleeAttackInstanceData State;
	EStateTreeRunStatus Status = EStateTreeRunStatus::Running;
	TWeakObjectPtr<AAIController> Controller;
	TWeakObjectPtr<ACharacter> Character;
	TWeakObjectPtr<URPGAbilitySystemComponent> ASC;
	TWeakObjectPtr<AActor> Target;
	FGameplayAbilitySpecHandle Spec;
	uint32 ActorInfoGeneration = 0;
	FRPGId Id;
	TStrongObjectPtr<const UAbilityAsset> Asset;
};
