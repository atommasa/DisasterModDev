// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Conditions/RPGCondition.h"
#include "WorldConditionQuery.h"
#include "WorldConditionContext.h"
#include "Kismet/BlueprintFunctionLibrary.h"
#include "RPGConditionQuery.generated.h"

// Function-local data passed to the engine evaluator. It is never stored in a definition or query state.
USTRUCT()
struct FRPGConditionEvaluation
{
	GENERATED_BODY()
public:
	UObject* Source = nullptr;
	UObject* Context = nullptr;
	bool bError = false;
};

UCLASS()
class RPGCORE_API URPGConditionSchema : public UWorldConditionSchema
{
	GENERATED_BODY()
public:
	URPGConditionSchema();
	virtual bool IsStructAllowed(const UScriptStruct* Struct) const override;
	FWorldConditionContextDataRef GetEvaluationRef() const { return EvaluationRef; }
private:
	FWorldConditionContextDataRef EvaluationRef;
};

// Adapts the shared UObject predicate to the official WorldConditions expression editor and evaluator.
USTRUCT(meta=(DisplayName="Condition Object"))
struct RPGCORE_API FWorldConditionRPGPredicate : public FWorldConditionBase
{
	GENERATED_BODY()
public:
	virtual bool Initialize(const UWorldConditionSchema& Schema) override;
	virtual FWorldConditionResult IsTrue(const FWorldConditionContext& Context) const override;
	virtual FText GetDescription() const override;
public:
	UPROPERTY(EditAnywhere, Instanced, Category="Condition")
	TObjectPtr<URPGCondition> Condition;
private:
	FWorldConditionContextDataRef EvaluationRef;
};

// Reusable one-shot expression. The engine owns AND/OR/NOT, parentheses UI, serialization and evaluation order.
USTRUCT(BlueprintType)
struct RPGCORE_API FRPGConditionQuery
{
	GENERATED_BODY()
public:
	FRPGConditionQuery();
	bool Evaluate(UObject* Source, UObject* Context, FString& Diagnostic) const;
	bool Validate(FString& Diagnostic) const;
	bool HasConditions() const;
	bool Serialize(FArchive& Ar);
public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Conditions")
	FWorldConditionQueryDefinition Conditions;
private:
#if WITH_EDITORONLY_DATA
	// Expose dynamic-row subobjects to Blueprint reinstancing, which cannot discover FInstancedStruct payloads.
	UPROPERTY(Instanced)
	TArray<TObjectPtr<URPGCondition>> InstancedConditions;
#endif
	// Preserve invalid authored rows through Cook; the engine normally skips empty rows.
	int32 SavedConditionCount = 0;
	bool bSavedConfigurationValid = true;
};

template<> struct TStructOpsTypeTraits<FRPGConditionQuery> : TStructOpsTypeTraitsBase2<FRPGConditionQuery>
{
	enum { WithSerializer = true, WithCopy = true };
};

UCLASS()
class RPGCORE_API URPGConditionLibrary : public UBlueprintFunctionLibrary
{
	GENERATED_BODY()
public:
	UFUNCTION(BlueprintPure, Category="Condition", meta=(DefaultToSelf="ContextObject"))
	static bool EvaluateConditionQuery(const FRPGConditionQuery& Query, UObject* ContextObject, UObject* SourceObject, FString& Diagnostic);
};
