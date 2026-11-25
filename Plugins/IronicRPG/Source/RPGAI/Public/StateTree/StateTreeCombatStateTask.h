// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "StateTreeTaskBase.h"
#include "StateTreeCombatStateTask.generated.h"

USTRUCT()
struct RPGAI_API FStateTreeCombatStateTaskInstanceData
{
	GENERATED_BODY()

	// Bind the controlled character, not its engagement target.
	UPROPERTY(EditAnywhere, Category = Input)
	TObjectPtr<AActor> Actor = nullptr;
};

/** Requests combat entry once. Existing combat state is also a success. */
USTRUCT(meta=(DisplayName="RPG Enter Combat", Category="RPG|AI"))
struct RPGAI_API FStateTreeEnterCombatTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
public:
	using FInstanceDataType = FStateTreeCombatStateTaskInstanceData;
	FStateTreeEnterCombatTask();
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
};

/** Requests combat exit once. Already being outside combat is also a success. */
USTRUCT(meta=(DisplayName="RPG Exit Combat", Category="RPG|AI"))
struct RPGAI_API FStateTreeExitCombatTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
public:
	using FInstanceDataType = FStateTreeCombatStateTaskInstanceData;
	FStateTreeExitCombatTask();
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
};
