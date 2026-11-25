// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "StateTreeConditionBase.h"
#include "StateTreeCombatStateCondition.generated.h"

USTRUCT()
struct RPGAI_API FStateTreeCombatStateConditionInstanceData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = Input)
	TObjectPtr<AActor> Actor = nullptr;
};

/** Tests the character's combat state without changing it. */
USTRUCT(meta=(DisplayName = "RPG Is In Combat", Category = "RPG|AI"))
struct RPGAI_API FStateTreeCombatStateCondition : public FStateTreeConditionCommonBase
{
	GENERATED_BODY()

	using FInstanceDataType = FStateTreeCombatStateConditionInstanceData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;

#if WITH_EDITOR
	virtual FText GetDescription(const FGuid& ID, FStateTreeDataView InstanceDataView, const IStateTreeBindingLookup& BindingLookup, EStateTreeNodeFormatting Formatting = EStateTreeNodeFormatting::Text) const override;
#endif // WITH_EDITOR

	UPROPERTY(EditAnywhere, Category = Parameter)
	bool bExpectedInCombat = true;
};
