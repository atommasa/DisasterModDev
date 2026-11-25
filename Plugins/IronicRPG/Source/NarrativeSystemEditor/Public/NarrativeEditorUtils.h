// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "RPGGraphEditorUtils.h"

class UToolMenu;
class UNarrativeNodeInfo;

class NARRATIVESYSTEMEDITOR_API FNarrativeEditorUtils : public FRPGGraphEditorUtils
{
public:
    static class UNarrativeNodeInfo* GetNodeInfo(const UEdGraphNode* Node);
    static bool CanDisableNode(const UEdGraphNode* Node);
    static FText GetNodePreviewStatus(const UNarrativeNodeInfo* Info);
    static void AddNodePreviewMenu(UToolMenu* Menu, UEdGraphNode* Node, bool bReadOnly);

    static class UNarrativeRuntimeGraph* BuildRuntimeGraph(UEdGraph* SourceGraph, UObject* Outer);

    // Backward-compatible name for the dialogue event graph helper.
    static UEdGraph* GetOrCreateGraph(UBlueprint* InBlueprint, FName DialogueEventGraphName);
    static UEdGraph* GetOrCreateFunctionGraph(UBlueprint* InBlueprint, FName FunctionName, UFunction* SignatureFunction = nullptr);
};
