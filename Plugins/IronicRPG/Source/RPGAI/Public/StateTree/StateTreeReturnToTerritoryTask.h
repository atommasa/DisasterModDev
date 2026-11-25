// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Tasks/StateTreeAITask.h"
#include "StateTreeConditionBase.h"
#include "StateTreeReturnToTerritoryTask.generated.h"

class AAIController;
class UAITask_MoveTo;

USTRUCT()
struct RPGAI_API FStateTreeReturnToTerritoryInstanceData
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, Category=Context)
	TObjectPtr<AAIController> AIController = nullptr;

	UPROPERTY(Transient)
	TObjectPtr<UAITask_MoveTo> MoveTask = nullptr;

	TWeakObjectPtr<APawn> BoundPawn;
	float RetryRemaining = 0.0f;
};

/** Returns to the bound home position. Navigation failure retries without reopening combat. */
USTRUCT(meta=(DisplayName="RPG Return To Combat Territory", Category="RPG|AI"))
struct RPGAI_API FStateTreeReturnToTerritoryTask : public FStateTreeAIActionTaskBase
{
	GENERATED_BODY()
public:
	using FInstanceDataType = FStateTreeReturnToTerritoryInstanceData;
	FStateTreeReturnToTerritoryTask();
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
private:
	static EStateTreeRunStatus Update(FInstanceDataType& Data, float DeltaTime);
	static void CancelMove(FInstanceDataType& Data);
};

USTRUCT()
struct RPGAI_API FStateTreeReturningToTerritoryInstanceData
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, Category=Input)
	TObjectPtr<AActor> Actor = nullptr;
};

/** Use on a high-priority Return branch and on combat interruption transitions. */
USTRUCT(meta=(DisplayName="RPG Is Returning To Territory", Category="RPG|AI"))
struct RPGAI_API FStateTreeReturningToTerritoryCondition : public FStateTreeConditionCommonBase
{
	GENERATED_BODY()
public:
	using FInstanceDataType = FStateTreeReturningToTerritoryInstanceData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;
};
