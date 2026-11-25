// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "StateTreeConditionBase.h"
#include "StateTreePartyCombatSignalCondition.generated.h"

USTRUCT()
struct RPGAI_API FStateTreePartyCombatSignalInstanceData
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, Category = Input)
	TObjectPtr<AActor> Actor = nullptr;
};

/** Reads a fresh party combat clue. It does not enter combat or choose a target. */
USTRUCT(meta=(DisplayName="RPG Has Party Combat Signal", Category="RPG|AI"))
struct RPGAI_API FStateTreePartyCombatSignalCondition : public FStateTreeConditionCommonBase
{
	GENERATED_BODY()
public:
	using FInstanceDataType = FStateTreePartyCombatSignalInstanceData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;
};
