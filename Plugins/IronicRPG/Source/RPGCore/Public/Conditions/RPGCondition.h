// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "RPGCondition.generated.h"

// Reusable immutable predicate definition. Each evaluation runs on a temporary independent instance.
UCLASS(Abstract, BlueprintType, Blueprintable, EditInlineNew, DefaultToInstanced)
class RPGCORE_API URPGCondition : public UObject
{
	GENERATED_BODY()
public:
	virtual UWorld* GetWorld() const override;
	UFUNCTION(BlueprintPure, Category="Condition")
	UObject* GetContextObject() const { return EvaluationContext.Get(); }
	UFUNCTION(BlueprintPure, Category="Condition")
	UObject* GetSourceObject() const { return EvaluationSource.Get(); }
	UFUNCTION(BlueprintNativeEvent, Category="Condition")
	bool ExecuteCondition() const;
	virtual bool ExecuteCondition_Implementation() const { return false; }
	UFUNCTION(BlueprintNativeEvent, Category="Condition")
	FText GetConditionText(bool bInverse) const;
	virtual FText GetConditionText_Implementation(bool bInverse) const { return FText(); }
	bool Evaluate(UObject* Source, UObject* Context, bool& Result) const;
private:
	UPROPERTY(Transient, DuplicateTransient)
	TWeakObjectPtr<UObject> EvaluationSource;
	UPROPERTY(Transient, DuplicateTransient)
	TWeakObjectPtr<UObject> EvaluationContext;
};
