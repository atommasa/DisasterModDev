// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "StateTreeConditionBase.h"
#include "StateTreeStoryModeCondition.generated.h"

USTRUCT()
struct RPGAI_API FStateTreeStoryModeInstanceData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category=Input)
	TObjectPtr<AActor> Actor = nullptr;

	UPROPERTY(EditAnywhere, Category=Parameter)
	bool bExpectedRequested = true;
};

USTRUCT(meta=(DisplayName="RPG Story Mode Requested", Category="RPG|AI"))
struct RPGAI_API FStateTreeStoryModeCondition : public FStateTreeConditionCommonBase
{
	GENERATED_BODY()

public:
	using FInstanceDataType = FStateTreeStoryModeInstanceData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;
};
