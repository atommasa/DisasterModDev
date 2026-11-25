// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "EdGraph/EdGraphNode.h"

struct RPGGRAPHEDITOR_API FRPGGraphCompilePolicy
{
	TFunction<bool(const UEdGraphNode*)> IsExecutable;
	TFunction<bool(const UEdGraphNode*)> IsEntry;
	bool bRequireSingleEntry = true;
	bool bAllowMultipleInputs = true;
	bool bAllowOutputFanOut = false;
};

struct RPGGRAPHEDITOR_API FRPGGraphCompiledNode
{
	UEdGraphNode* Source = nullptr;
	TArray<UEdGraphPin*> Inputs;
	TArray<UEdGraphPin*> Outputs;
};

struct RPGGRAPHEDITOR_API FRPGGraphCompiledEdge
{
	UEdGraphPin* From = nullptr;
	UEdGraphPin* To = nullptr;
};

// An editor-only validated view. The domain exporter creates its own cookable data from these source objects.
struct RPGGRAPHEDITOR_API FRPGGraphCompilationPlan
{
	TArray<FRPGGraphCompiledNode> Nodes;
	TArray<FRPGGraphCompiledEdge> Edges;
	TArray<UEdGraphNode*> Entries;
};

class RPGGRAPHEDITOR_API FRPGGraphCompiler
{
public:
	// No partial plan is returned on failure. Graph order and pin order are preserved.
	static bool BuildTopology(UEdGraph* Graph, const FRPGGraphCompilePolicy& Policy, FRPGGraphCompilationPlan& Plan, FString& Diagnostic);
};
