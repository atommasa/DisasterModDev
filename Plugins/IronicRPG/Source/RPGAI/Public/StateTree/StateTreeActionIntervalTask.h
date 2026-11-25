// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "StateTreeConditionBase.h"
#include "StateTreeTaskBase.h"
#include "StateTreeActionIntervalTask.generated.h"

USTRUCT()
struct RPGAI_API FStateTreeStartActionIntervalInstanceData
{
	GENERATED_BODY()
public:
	/** The interval owner; bind the pawn to preserve its interval across controller changes. */
	UPROPERTY(EditAnywhere, Category = Input)
	TObjectPtr<AActor> Actor = nullptr;

	UPROPERTY(EditAnywhere, Category = Parameter)
	FGameplayTag IntervalTag;

	UPROPERTY(EditAnywhere, Category = Parameter, meta=(ClampMin="0.0", Units="s"))
	float MinInterval = 1.0f;

	UPROPERTY(EditAnywhere, Category = Parameter, meta=(ClampMin="0.0", Units="s"))
	float MaxInterval = 1.0f;

	UPROPERTY(EditAnywhere, Category = Output)
	bool bStarted = false;

	/** A snapshot at entry, not a continuously updated countdown. */
	UPROPERTY(EditAnywhere, Category = Output, meta=(Units="s"))
	float RemainingTime = 0.0f;
};

/** Attempts to acquire an action interval once, then immediately succeeds or fails. Never waits or resets on exit. */
USTRUCT(meta=(DisplayName="RPG Try Start Action Interval", Category="RPG|Timing"))
struct RPGAI_API FStateTreeStartActionIntervalTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
public:
	using FInstanceDataType = FStateTreeStartActionIntervalInstanceData;
	FStateTreeStartActionIntervalTask();
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
};

USTRUCT()
struct RPGAI_API FStateTreeActionIntervalConditionInstanceData
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, Category = Input)
	TObjectPtr<AActor> Actor = nullptr;

	UPROPERTY(EditAnywhere, Category = Parameter)
	FGameplayTag IntervalTag;

	UPROPERTY(EditAnywhere, Category = Parameter)
	bool bExpectedReady = true;
};

/** Read-only readiness preview. Invalid inputs fail even when checking for an interval that is not ready. */
USTRUCT(meta=(DisplayName="RPG Is Action Interval Ready", Category="RPG|Timing"))
struct RPGAI_API FStateTreeActionIntervalCondition : public FStateTreeConditionCommonBase
{
	GENERATED_BODY()
public:
	using FInstanceDataType = FStateTreeActionIntervalConditionInstanceData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;
};
