// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "StateTreeConditionBase.h"
#include "StateTreeLastSeenLocationCondition.generated.h"

class AAIController;

USTRUCT()
struct RPGAI_API FStateTreeLastSeenLocationConditionInstanceData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = Input)
	TObjectPtr<AAIController> AIController = nullptr;
};

/** Selects investigation only while the controller has a fresh Sight clue. */
USTRUCT(meta=(DisplayName = "RPG Has Fresh Last Seen Location", Category = "RPG|AI"))
struct RPGAI_API FStateTreeLastSeenLocationCondition : public FStateTreeConditionCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FStateTreeLastSeenLocationConditionInstanceData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;

#if WITH_EDITOR
	virtual FText GetDescription(const FGuid& ID, FStateTreeDataView InstanceDataView, const IStateTreeBindingLookup& BindingLookup, EStateTreeNodeFormatting Formatting = EStateTreeNodeFormatting::Text) const override;
#endif // WITH_EDITOR
};
