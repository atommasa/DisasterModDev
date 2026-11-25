// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "Compiler/RPGBlueprintCompiler.h"
#include "QuestBlueprint.h"

class FQuestCompilerContext : public FRPGBlueprintCompilerContext
{
public:
	FQuestCompilerContext(UBlueprint* Blueprint, FCompilerResultsLog& Log, const FKismetCompilerOptions& Options)
		: FRPGBlueprintCompilerContext(Blueprint, UQuestBlueprintGeneratedClass::StaticClass(), Log, Options) {}
	virtual void PreCompile() override;
	virtual void FinishCompilingClass(UClass* Class) override;
};

class FQuestBlueprintCompiler : public IBlueprintCompiler
{
public:
	virtual bool CanCompile(const UBlueprint* Blueprint) override;
	virtual void Compile(UBlueprint* Blueprint, const FKismetCompilerOptions& Options, FCompilerResultsLog& Log) override;
	virtual bool GetBlueprintTypesForClass(UClass* ParentClass, UClass*& BlueprintClass, UClass*& GeneratedClass) const override;
};
