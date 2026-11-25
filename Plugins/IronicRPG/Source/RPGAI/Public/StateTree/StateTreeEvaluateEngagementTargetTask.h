// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "Tasks/StateTreeAITask.h"
#include "StateTreeEvaluateEngagementTargetTask.generated.h"

class AAIController;

USTRUCT()
struct RPGAI_API FStateTreeEvaluateEngagementTargetInstanceData
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, Category = Context)
	TObjectPtr<AAIController> AIController = nullptr;
	UPROPERTY(EditAnywhere, Category = Output)
	TObjectPtr<AActor> TargetActor = nullptr;
};

/** Evaluates through the controller policy once and reports the committed result. */
USTRUCT(meta=(DisplayName = "RPG Evaluate Engagement Target", Category = "RPG|AI"))
struct RPGAI_API FStateTreeEvaluateEngagementTargetTask : public FStateTreeAITaskBase
{
	GENERATED_BODY()
	using FInstanceDataType = FStateTreeEvaluateEngagementTargetInstanceData;
	FStateTreeEvaluateEngagementTargetTask();
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
};
