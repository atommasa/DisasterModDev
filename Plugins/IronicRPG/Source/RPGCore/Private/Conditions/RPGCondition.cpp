// Copyright Ironic Studio. All Rights Reserved.
#include "Conditions/RPGCondition.h"
#include "UObject/StrongObjectPtr.h"

UWorld* URPGCondition::GetWorld() const
{
	const UObject* Context = EvaluationContext.Get();
	if (!Context) { Context = EvaluationSource.Get(); }
	return Context ? Context->GetWorld() : nullptr;
}

bool URPGCondition::Evaluate(UObject* Source, UObject* Context, bool& Result) const
{
	Result = false;
	static thread_local int32 Depth = 0;
	if (Depth >= 32 || !IsValid(this) || GetClass()->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists))
	{ return false; }
	TGuardValue<int32> Guard(Depth, Depth + 1);
	TStrongObjectPtr<const URPGCondition> Definition(this);
	TStrongObjectPtr<UObject> SourceAlive(Source);
	TStrongObjectPtr<UObject> ContextAlive(Context);
	TStrongObjectPtr<URPGCondition> Instance(DuplicateObject<URPGCondition>(this, Source ? Source : GetTransientPackage()));
	Instance->ClearFlags(RF_Public | RF_Standalone | RF_ArchetypeObject);
	Instance->SetFlags(RF_Transient);
	Instance->EvaluationSource = Source;
	Instance->EvaluationContext = Context;
	Result = Instance->ExecuteCondition();
	return true;
}
