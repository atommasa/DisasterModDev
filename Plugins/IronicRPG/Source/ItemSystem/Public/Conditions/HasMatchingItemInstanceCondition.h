// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "Conditions/RPGCondition.h"
#include "Items/ItemInstanceTypes.h"
#include "HasMatchingItemInstanceCondition.generated.h"

/** Checks the inventory belonging to the evaluation context's GameInstance. */
UCLASS(meta=(DisplayName="Has Matching Item Instance"))
class ITEMSYSTEM_API UHasMatchingItemInstanceCondition : public URPGCondition
{
	GENERATED_BODY()

public:
	virtual bool ExecuteCondition_Implementation() const override;
	virtual FText GetConditionText_Implementation(bool bInverse) const override;

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Condition", meta=(ShowOnlyInnerProperties))
	FItemInteractionRequirement Requirement;
};
