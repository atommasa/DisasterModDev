// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Tasks/StateTreeAITask.h"
#include "StateTreeGetLastSeenLocationTask.generated.h"

class AAIController;

USTRUCT()
struct RPGAI_API FStateTreeGetLastSeenLocationInstanceData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = Context)
	TObjectPtr<AAIController> AIController = nullptr;

	UPROPERTY(EditAnywhere, Category = Output)
	FVector Destination = FVector::ZeroVector;
};

/** Captures a fresh last-seen Sight point for the following Move To task. */
USTRUCT(meta=(DisplayName = "RPG Get Last Seen Location", Category = "RPG|AI"))
struct RPGAI_API FStateTreeGetLastSeenLocationTask : public FStateTreeAITaskBase
{
	GENERATED_BODY()

	using FInstanceDataType = FStateTreeGetLastSeenLocationInstanceData;

	FStateTreeGetLastSeenLocationTask();
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
};
