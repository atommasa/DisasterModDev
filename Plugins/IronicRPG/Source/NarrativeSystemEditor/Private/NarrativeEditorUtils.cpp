// Copyright Ironic Studio. All Rights Reserved.

#include "NarrativeEditorUtils.h"
#include "Compiler/RPGGraphCompiler.h"
#include "NarrativeRuntimeGraph.h"
#include "Nodes/NarrativeGraphNodeBase.h"
#include "Nodes/NarrativeStartGraphNode.h"
#include "Nodes/NarrativeConditionalStartNode.h"
#include "Nodes/NarrativePlayerOptionsNodeInfo.h"
#include "Nodes/NarrativeBranchNodeInfo.h"
#include "Nodes/NarrativeNodeKnot.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "ScopedTransaction.h"
#include "ToolMenu.h"
#include "UObject/UnrealType.h"

UNarrativeNodeInfo* FNarrativeEditorUtils::GetNodeInfo(const UEdGraphNode* Node)
{
    if (const auto* Narrative = Cast<UNarrativeGraphNodeBase>(Node)) { return Narrative->GetNarrativeNodeInfo(); }
    if (const auto* Knot = Cast<UNarrativeNodeKnot>(Node)) { return Knot->GetNarrativeNodeInfo(); }
    return nullptr;
}

bool FNarrativeEditorUtils::CanDisableNode(const UEdGraphNode* Node)
{
    return Node && !Node->IsA<UNarrativeStartGraphNode>() && !Node->IsA<UNarrativeConditionalStartNode>() &&
        !Node->IsA<UNarrativeNodeKnot>() && GetNodeInfo(Node) != nullptr;
}

FText FNarrativeEditorUtils::GetNodePreviewStatus(const UNarrativeNodeInfo* Info)
{
    // Structural nodes use the base payload, which older graphs may own directly instead of through the node.
    if (!Info || Info->GetClass() == UNarrativeNodeInfo::StaticClass()) { return FText(); }
    if (!Info->bEnabledInEditor)
    {
        return NSLOCTEXT("NarrativeEditor", "DisabledNodePreview", "DISABLED (EDITOR ONLY)");
    }
    if (const auto* Branch = Cast<UNarrativeBranchNodeInfo>(Info))
    {
        if (Branch->EditorResultOverride == ENarrativeBranchPreviewResult::ForceTrue)
        {
            return NSLOCTEXT("NarrativeEditor", "ForcedTruePreview", "FORCE TRUE (EDITOR ONLY)");
        }
        if (Branch->EditorResultOverride == ENarrativeBranchPreviewResult::ForceFalse)
        {
            return NSLOCTEXT("NarrativeEditor", "ForcedFalsePreview", "FORCE FALSE (EDITOR ONLY)");
        }
    }
    return FText();
}

namespace NarrativeNodePreview
{
    void ChangeProperty(UEdGraphNode* Node, FProperty* Property, TFunctionRef<void(UNarrativeNodeInfo*)> SetValue)
    {
        UNarrativeNodeInfo* Info = FNarrativeEditorUtils::GetNodeInfo(Node);
        if (!IsValid(Node) || !FNarrativeEditorUtils::CanDisableNode(Node) || !Info || !Property) { return; }
        const FScopedTransaction Transaction(NSLOCTEXT("NarrativeEditor", "ChangeNodePreview", "Change Narrative Node Preview"));
        Node->Modify();
        Info->SetFlags(RF_Transactional);
        Info->Modify();
        Info->PreEditChange(Property);
        SetValue(Info);
        FPropertyChangedEvent Event(Property, EPropertyChangeType::ValueSet);
        Info->PostEditChangeProperty(Event);
        if (UBlueprint* Blueprint = FBlueprintEditorUtils::FindBlueprintForNode(Node))
        {
            FBlueprintEditorUtils::MarkBlueprintAsModified(Blueprint);
        }
        Node->GetGraph()->NotifyGraphChanged();
    }
}

void FNarrativeEditorUtils::AddNodePreviewMenu(UToolMenu* Menu, UEdGraphNode* Node, bool bReadOnly)
{
    if (!Menu || !CanDisableNode(Node)) { return; }
    const TWeakObjectPtr<UEdGraphNode> WeakNode(Node);
    FToolMenuSection& Section = Menu->AddSection("NarrativePreview", NSLOCTEXT("NarrativeEditor", "PreviewSection", "Editor Preview"));
    const FToolMenuCanExecuteAction CanEdit = FToolMenuCanExecuteAction::CreateLambda([WeakNode, bReadOnly](const FToolMenuContext&)
    {
        return !bReadOnly && WeakNode.IsValid() && FNarrativeEditorUtils::CanDisableNode(WeakNode.Get());
    });
    Section.AddMenuEntry("NarrativeEnabled", NSLOCTEXT("NarrativeEditor", "NodeEnabled", "Enabled"),
        NSLOCTEXT("NarrativeEditor", "NodeEnabledTooltip",
            "Editor/PIE only. Disable to skip this node's behavior and follow output 0. Packaged games always execute the original node."),
        FSlateIcon(), FToolUIAction(FToolMenuExecuteAction::CreateLambda([WeakNode](const FToolMenuContext&)
        {
            auto* Info = FNarrativeEditorUtils::GetNodeInfo(WeakNode.Get());
            if (!Info) { return; }
            NarrativeNodePreview::ChangeProperty(WeakNode.Get(),
                FindFProperty<FBoolProperty>(UNarrativeNodeInfo::StaticClass(), GET_MEMBER_NAME_CHECKED(UNarrativeNodeInfo, bEnabledInEditor)),
                [](UNarrativeNodeInfo* Target) { Target->bEnabledInEditor = !Target->bEnabledInEditor; });
        }), CanEdit, FToolMenuGetActionCheckState::CreateLambda([WeakNode](const FToolMenuContext&)
        {
            const auto* Info = FNarrativeEditorUtils::GetNodeInfo(WeakNode.Get());
            return Info && Info->bEnabledInEditor ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
        })), EUserInterfaceActionType::ToggleButton);
    if (!Cast<UNarrativeBranchNodeInfo>(GetNodeInfo(Node))) { return; }
    const UEnum* ResultEnum = StaticEnum<ENarrativeBranchPreviewResult>();
    for (const auto Result : { ENarrativeBranchPreviewResult::UseCondition, ENarrativeBranchPreviewResult::ForceTrue,
        ENarrativeBranchPreviewResult::ForceFalse })
    {
        const FName Name(*FString::Printf(TEXT("NarrativeBranchPreview%d"), static_cast<int32>(Result)));
        Section.AddMenuEntry(Name, ResultEnum->GetDisplayNameTextByValue(static_cast<int64>(Result)),
            NSLOCTEXT("NarrativeEditor", "BranchPreviewTooltip",
                "Editor/PIE only. Force the final branch result without calling the condition. Disabled nodes still follow output 0."),
            FSlateIcon(), FToolUIAction(FToolMenuExecuteAction::CreateLambda([WeakNode, Result](const FToolMenuContext&)
            {
                NarrativeNodePreview::ChangeProperty(WeakNode.Get(),
                    FindFProperty<FEnumProperty>(UNarrativeBranchNodeInfo::StaticClass(),
                        GET_MEMBER_NAME_CHECKED(UNarrativeBranchNodeInfo, EditorResultOverride)),
                    [Result](UNarrativeNodeInfo* Target) { CastChecked<UNarrativeBranchNodeInfo>(Target)->EditorResultOverride = Result; });
            }), FToolMenuCanExecuteAction::CreateLambda([CanEdit, WeakNode](const FToolMenuContext& Context)
            {
                const auto* Info = FNarrativeEditorUtils::GetNodeInfo(WeakNode.Get());
                return CanEdit.Execute(Context) && Info && Info->bEnabledInEditor;
            }), FToolMenuGetActionCheckState::CreateLambda([WeakNode, Result](const FToolMenuContext&)
            {
                const auto* Info = Cast<UNarrativeBranchNodeInfo>(FNarrativeEditorUtils::GetNodeInfo(WeakNode.Get()));
                return Info && Info->EditorResultOverride == Result ? ECheckBoxState::Checked : ECheckBoxState::Unchecked;
            })), EUserInterfaceActionType::RadioButton);
    }
}

UNarrativeRuntimeGraph* FNarrativeEditorUtils::BuildRuntimeGraph(UEdGraph* SourceGraph, UObject* Outer)
{
    if (!Outer) { return nullptr; }
    FRPGGraphCompilePolicy Policy;
    Policy.IsExecutable = [](const UEdGraphNode* Node) { return Node->IsA<UNarrativeGraphNodeBase>(); };
    Policy.IsEntry = [](const UEdGraphNode* Node) { return Node->IsA<UNarrativeStartGraphNode>(); };
    Policy.bAllowMultipleInputs = false;
    FRPGGraphCompilationPlan Plan;
    FString Diagnostic;
    if (!FRPGGraphCompiler::BuildTopology(SourceGraph, Policy, Plan, Diagnostic)) { return nullptr; }
    auto* Graph = NewObject<UNarrativeRuntimeGraph>(Outer);
    TMap<UEdGraphNode*, UNarrativeRuntimeNode*> Nodes;
    TMap<UEdGraphPin*, UNarrativeRuntimePin*> Pins;
    for (const auto& Source : Plan.Nodes)
    {
        auto* NarrativeNode = CastChecked<UNarrativeGraphNodeBase>(Source.Source);
        auto* Node = NewObject<UNarrativeRuntimeNode>(Graph);
        Node->NodeGuid = Source.Source->NodeGuid;
        Node->Position = FVector2D(Source.Source->NodePosX, Source.Source->NodePosY);
        if (const auto* Info = NarrativeNode->GetNarrativeNodeInfo())
        {
            Node->NodeInfo = DuplicateObject<UNarrativeNodeInfo>(Info, Node);
            if (Policy.IsEntry(Source.Source) || NarrativeNode->IsA<UNarrativeConditionalStartNode>())
            { Node->NodeInfo->bEnabledInEditor = true; }
            Node->NodeInfo->NodeGuid = Node->NodeGuid;
            Node->NodeInfo->CallableBindingName = NarrativeNode->CreateCallableBindingName();
        }
        for (UEdGraphPin* SourcePin : Source.Source->Pins)
        {
            auto* Pin = NewObject<UNarrativeRuntimePin>(Node);
            Pin->PinId = SourcePin->PinId;
            Pin->PinName = SourcePin->PinName;
            Pin->Parent = Node;
            if (SourcePin->Direction == EGPD_Input) { Node->InputPin = Pin; }
            else
            {
                if (const auto* Options = Cast<UNarrativePlayerOptionsNodeInfo>(Node->NodeInfo))
                {
                    const int32 Index = Node->OutputPins.Num();
                    if (Options->Options.IsValidIndex(Index)) { Pin->OptionGuid = Options->Options[Index].OptionGuid; }
                }
                Node->OutputPins.Add(Pin);
            }
            Pins.Add(SourcePin, Pin);
        }
        Nodes.Add(Source.Source, Node);
        Graph->Nodes.Add(Node);
        if (NarrativeNode->IsA<UNarrativeConditionalStartNode>()) { Graph->ConditionalStarts.Add(Node); }
    }
    Graph->EntryNode = Nodes.FindChecked(Plan.Entries[0]);
    for (const auto& Edge : Plan.Edges) { Pins.FindChecked(Edge.From)->Connection = Pins.FindChecked(Edge.To); }
    return Graph;
}

UEdGraph* FNarrativeEditorUtils::GetOrCreateGraph(UBlueprint* InBlueprint, FName DialogueEventGraphName)
{
    return FRPGGraphEditorUtils::GetOrCreateUbergraphPage(InBlueprint, DialogueEventGraphName);
}

UEdGraph* FNarrativeEditorUtils::GetOrCreateFunctionGraph(UBlueprint* InBlueprint, FName FunctionName, UFunction* SignatureFunction)
{
    return FRPGGraphEditorUtils::GetOrCreateFunctionGraph(InBlueprint, FunctionName, SignatureFunction);
}
