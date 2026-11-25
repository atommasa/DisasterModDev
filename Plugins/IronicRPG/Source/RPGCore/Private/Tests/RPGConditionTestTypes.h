// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "Conditions/RPGConditionQuery.h"
#include "RPGConditionTestTypes.generated.h"

UCLASS(Hidden)
class URPGConditionTestContext : public UObject
{
	GENERATED_BODY()
public:
	UPROPERTY()
	TObjectPtr<UObject> ExpectedSource;
	int32 Evaluations = 0;
	bool bValue = true;
};

UCLASS(Hidden, NotBlueprintable)
class URPGConditionTestPredicate : public URPGCondition
{
	GENERATED_BODY()
public:
	virtual bool ExecuteCondition_Implementation() const override
	{
		++LocalEvaluations;
		if (auto* Context = Cast<URPGConditionTestContext>(GetContextObject()))
		{
			++Context->Evaluations;
			if (bCollectGarbage) { CollectGarbage(RF_NoFlags); }
			return GetSourceObject() == Context->ExpectedSource && bValue && Context->bValue;
		}
		return bValue;
	}
public:
	UPROPERTY(EditAnywhere, Category="Test")
	bool bValue = true;
	UPROPERTY()
	bool bCollectGarbage = false;
	mutable int32 LocalEvaluations = 0;
};
