// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "StateTreeTaskBase.h"
#include "StateTreeExecutionContext.h"
#include "StateTreeSlotContractTestTypes.generated.h"
USTRUCT()
struct FSlotHoldData
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, Category = Input, meta=(Optional))
	float Value = 0;
};
USTRUCT(meta=(Hidden))
struct FSlotHoldTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()
	virtual const UStruct* GetInstanceDataType() const override { return FSlotHoldData::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext&, const FStateTreeTransitionResult&) const override
	{ return EStateTreeRunStatus::Running; }
};
