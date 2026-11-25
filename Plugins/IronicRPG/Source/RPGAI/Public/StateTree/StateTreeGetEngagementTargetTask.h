// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Tasks/StateTreeAITask.h"
#include "StateTreeGetEngagementTargetTask.generated.h"

class AAIController;

USTRUCT()
struct RPGAI_API FStateTreeGetEngagementTargetInstanceData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = Context)
	TObjectPtr<AAIController> AIController = nullptr;

	UPROPERTY(EditAnywhere, Category = Output)
	TObjectPtr<AActor> TargetActor = nullptr;
};

/** Exposes the controller's selected engagement target to later StateTree tasks. */
USTRUCT(meta=(DisplayName = "RPG Get Engagement Target", Category = "RPG|AI"))
struct RPGAI_API FStateTreeGetEngagementTargetTask : public FStateTreeAITaskBase
{
	GENERATED_BODY()

	using FInstanceDataType = FStateTreeGetEngagementTargetInstanceData;

	FStateTreeGetEngagementTargetTask();
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;

private:
	static EStateTreeRunStatus UpdateTarget(FInstanceDataType& Data);
};
