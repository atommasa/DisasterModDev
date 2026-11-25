// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "StateTreeTaskBase.h"
#include "StateTreeExecutionContext.h"
#include "StateTreeConfigTestTypes.generated.h"

USTRUCT()
struct FStateTreeConfigProbeData
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, Category = Input)
	float Value = 0;
};

USTRUCT(meta=(Hidden))
struct FStateTreeConfigProbeTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
	using FInstanceDataType = FStateTreeConfigProbeData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override
	{
		return EStateTreeRunStatus::Running;
	}
};
