// Copyright Ironic Studio. All Rights Reserved.
#include "Conditions/RPGConditionQuery.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

URPGConditionSchema::URPGConditionSchema()
{
	EvaluationRef = AddContextDataDesc(TEXT("Evaluation"), FRPGConditionEvaluation::StaticStruct(), EWorldConditionContextDataType::Dynamic);
}

bool URPGConditionSchema::IsStructAllowed(const UScriptStruct* Struct) const
{
	return Struct == FWorldConditionRPGPredicate::StaticStruct();
}

bool FWorldConditionRPGPredicate::Initialize(const UWorldConditionSchema& Schema)
{
	const auto* SharedSchema = Cast<URPGConditionSchema>(&Schema);
	if (!SharedSchema) { return false; }
	EvaluationRef = SharedSchema->GetEvaluationRef();
	bCanCacheResult = false;
	return true;
}

FWorldConditionResult FWorldConditionRPGPredicate::IsTrue(const FWorldConditionContext& Context) const
{
	auto* Evaluation = Context.GetContextDataPtr<FRPGConditionEvaluation>(EvaluationRef);
	bool bResult = false;
	if (!Evaluation || !Condition || !Condition->Evaluate(Evaluation->Source, Evaluation->Context, bResult))
	{
		if (Evaluation) { Evaluation->bError = true; }
		return FWorldConditionResult(EWorldConditionResultValue::Invalid, false);
	}
	return FWorldConditionResult(bResult ? EWorldConditionResultValue::IsTrue : EWorldConditionResultValue::IsFalse, false);
}

FText FWorldConditionRPGPredicate::GetDescription() const
{
	if (!Condition) { return NSLOCTEXT("RPGCondition", "Missing", "No Condition Object"); }
	const FText Description = Condition->GetConditionText(false);
	return Description.IsEmpty() ? FText::FromName(Condition->GetClass()->GetFName()) : Description;
}

FRPGConditionQuery::FRPGConditionQuery() { Conditions.SetSchemaClass(URPGConditionSchema::StaticClass()); }

namespace RPGConditionQuery
{
#if WITH_EDITORONLY_DATA
	const TArray<FWorldConditionEditable>& Rows(const FWorldConditionQueryDefinition& Definition)
	{
		// The engine editor owns this private reflected array; avoid duplicating its authoring format or customization.
		const auto* Property = FindFProperty<FArrayProperty>(FWorldConditionQueryDefinition::StaticStruct(), TEXT("EditableConditions"));
		check(Property);
		return *Property->ContainerPtrToValuePtr<TArray<FWorldConditionEditable>>(&Definition);
	}
#endif

	bool Prepare(FWorldConditionQueryDefinition& Definition, int32 Count, bool bSavedValid, FString& Diagnostic)
	{
		Diagnostic.Reset();
		auto Fail = [&](const FString& Message) { Diagnostic = Message; return false; };
		if (Definition.GetSchemaClass() != URPGConditionSchema::StaticClass()) { return Fail(TEXT("Unsupported condition schema.")); }
#if WITH_EDITORONLY_DATA
		const auto& Editable = Rows(Definition);
		Count = Editable.Num();
		if (Count > 255) { return Fail(TEXT("Condition expressions support at most 255 rows.")); }
		for (int32 Index = 0; Index < Count; ++Index)
		{
			const auto& Row = Editable[Index];
			if (Row.Condition.GetScriptStruct() != FWorldConditionRPGPredicate::StaticStruct())
			{ return Fail(FString::Printf(TEXT("Condition row %d has no supported condition."), Index + 1)); }
			const auto& Predicate = Row.Condition.Get<FWorldConditionRPGPredicate>();
			if (!IsValid(Predicate.Condition) || Predicate.Condition->GetClass()->HasAnyClassFlags(CLASS_Abstract | CLASS_NewerVersionExists))
			{ return Fail(FString::Printf(TEXT("Condition row %d has no valid condition object."), Index + 1)); }
			if (Row.ExpressionDepth >= UE::WorldCondition::MaxExpressionDepth ||
				(Row.Operator != EWorldConditionOperator::And && Row.Operator != EWorldConditionOperator::Or &&
				!(Index == 0 && Row.Operator == EWorldConditionOperator::Copy)))
			{ return Fail(FString::Printf(TEXT("Condition row %d has an invalid expression operator or depth."), Index + 1)); }
		}
		if (!Definition.Initialize(nullptr)) { return Fail(TEXT("Condition expression could not be initialized.")); }
#else
		if (!bSavedValid) { return Fail(TEXT("Condition expression was saved with an invalid condition row.")); }
#endif
		const auto* Shared = Definition.GetSharedDefinition();
		const int32 ActualCount = Shared ? Shared->GetConditions().Num() : 0;
		if (ActualCount != Count || (Count > 0 && !Definition.IsValid()))
		{ return Fail(TEXT("Condition expression is incomplete or could not be linked.")); }
		return true;
	}
}

bool FRPGConditionQuery::HasConditions() const
{
#if WITH_EDITORONLY_DATA
	return !RPGConditionQuery::Rows(Conditions).IsEmpty();
#else
	return SavedConditionCount > 0;
#endif
}

bool FRPGConditionQuery::Validate(FString& Diagnostic) const
{
	FWorldConditionQueryDefinition Working = Conditions;
	return RPGConditionQuery::Prepare(Working, SavedConditionCount, bSavedConfigurationValid, Diagnostic);
}

bool FRPGConditionQuery::Evaluate(UObject* Source, UObject* Context, FString& Diagnostic) const
{
	TStrongObjectPtr<UObject> SourceAlive(Source);
	TStrongObjectPtr<UObject> ContextAlive(Context);
	FWorldConditionQueryDefinition Working = Conditions;
	if (!RPGConditionQuery::Prepare(Working, SavedConditionCount, bSavedConfigurationValid, Diagnostic)) { return false; }
	if (!Working.GetSharedDefinition()) { return true; }
	TArray<TStrongObjectPtr<URPGCondition>> Definitions;
	for (const FConstStructView Row : Working.GetSharedDefinition()->GetConditions())
	{ Definitions.Emplace(Row.Get<FWorldConditionRPGPredicate>().Condition.Get()); }
	const auto* Schema = GetDefault<URPGConditionSchema>();
	FRPGConditionEvaluation Evaluation;
	Evaluation.Source = Source; Evaluation.Context = Context;
	FWorldConditionContextData Data(*Schema);
	Data.SetContextData(Schema->GetEvaluationRef(), &Evaluation);
	FWorldConditionQueryState State;
	State.Initialize(Source ? *Source : (Context ? *Context : *GetTransientPackage()), Working);
	FWorldConditionContext QueryContext(State, Data);
	if (!QueryContext.Activate()) { Diagnostic = TEXT("Condition expression could not be activated."); return false; }
	const bool bResult = QueryContext.IsTrue();
	QueryContext.Deactivate();
	if (Evaluation.bError) { Diagnostic = TEXT("A condition object failed to evaluate or exceeded the recursion limit."); return false; }
	return bResult;
}

bool FRPGConditionQuery::Serialize(FArchive& Ar)
{
#if WITH_EDITORONLY_DATA
	if (Ar.IsSaving())
	{
		InstancedConditions.Reset();
		for (const auto& Row : RPGConditionQuery::Rows(Conditions))
		{
			if (const auto* Predicate = Row.Condition.GetPtr<FWorldConditionRPGPredicate>())
			{ if (Predicate->Condition) { InstancedConditions.AddUnique(Predicate->Condition); } }
		}
		SavedConditionCount = RPGConditionQuery::Rows(Conditions).Num();
		FString Diagnostic;
		bSavedConfigurationValid = Validate(Diagnostic);
		if (bSavedConfigurationValid) { Conditions.Initialize(nullptr); }
	}
#endif
	Ar << SavedConditionCount;
	Ar << bSavedConfigurationValid;
	if (Ar.IsLoading() || Ar.IsSaving() || Ar.IsCountingMemory() || Ar.IsObjectReferenceCollector())
	{
		if (Ar.WantBinaryPropertySerialization()) { StaticStruct()->SerializeBin(Ar, this); }
		else { StaticStruct()->SerializeTaggedProperties(Ar, reinterpret_cast<uint8*>(this), StaticStruct(), nullptr); }
	}
	return true;
}

bool URPGConditionLibrary::EvaluateConditionQuery(const FRPGConditionQuery& Query, UObject* ContextObject,
	UObject* SourceObject, FString& Diagnostic)
{
	return Query.Evaluate(SourceObject, ContextObject, Diagnostic);
}
