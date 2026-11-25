// Copyright Ironic Studio. All Rights Reserved.


#include "Blueprints/DialogueBlueprintCompiler.h"
#include "RPGGraphEditorUtils.h"
#include "Nodes/NarrativeStartGraphNode.h"
#include "Nodes/NarrativeConditionalStartNode.h"
#include "Nodes/NarrativeConditionalStartInfo.h"
#include "Nodes/NarrativePlayerOptionsNode.h"
#include "Nodes/NarrativeBranchNode.h"

#include "Nodes/DialogueVariableParsable.h"
#include "K2Node_FunctionEntry.h"
#include "K2Node_SwitchName.h"
#include "NarrativeEditorUtils.h"
#include "Nodes/NarrativeDialogueNodeInfo.h"
#include "Nodes/NarrativeCutsceneNodeInfo.h"
#include "Nodes/NarrativeQTENodeInfo.h"
#include "Nodes/NarrativeQTENode.h"
#include "Nodes/NarrativeShowUINodeInfo.h"
#include "Nodes/NarrativeMoveSpeakerNodeInfo.h"
#include "Nodes/NarrativeInteractionModeNodeInfo.h"
#include "Nodes/NarrativeGrantQuestNodeInfo.h"

void FDialogueCompilerContext::CopyTermDefaultsToDefaultObject(UObject* DefaultObject)
{
    FRPGBlueprintCompilerContext::CopyTermDefaultsToDefaultObject(DefaultObject);
    UDialogueBlueprintGeneratedClass* DialogueClass = Cast<UDialogueBlueprintGeneratedClass>(NewClass);
    if (!DialogueClass)
    {
        return;
    }
    UEdGraph* SourceGraph = FRPGGraphEditorUtils::GetGraphByName(Blueprint, UDialogueBlueprint::DialogueGraphName);
    if (UDialogue* Definition = Cast<UDialogue>(DefaultObject))
    {
        if (!Blueprint->GetBlueprintGuid().IsValid()) { Blueprint->GenerateNewGuid(); Blueprint->MarkPackageDirty(); }
        Definition->EnsureSpeakerGuids();
        for (const UEdGraphNode* Node : SequenceNodesToValidate)
        {
            const auto* NarrativeNode = CastChecked<UNarrativeGraphNodeBase>(Node);
            const auto* Cutscene = NarrativeNode->GetNodeInfoAs<UNarrativeCutsceneNodeInfo>();
            FString Diagnostic;
            TArray<FDialogueSequenceSpeakerBinding> Bindings;
            if (!Cutscene->ResolveSpeakerBindings(Definition, Bindings, Diagnostic))
            {
                MessageLog.Error(*FString::Printf(TEXT("@@: %s"), *Diagnostic), Node);
            }
            if (!Cutscene->ValidateEnemyGroupBindings(Diagnostic))
            { MessageLog.Error(*FString::Printf(TEXT("@@: %s"), *Diagnostic), Node); }
        }
        if (SourceGraph)
        {
            for (UEdGraphNode* Node : SourceGraph->Nodes)
            {
                if (UNarrativeGraphNodeBase* NarrativeNode = Cast<UNarrativeGraphNodeBase>(Node))
                {
                    if (auto* Info = NarrativeNode->GetNodeInfoAs<UNarrativeDialogueNodeInfo>()) { Info->SynchronizeSpeaker(Definition); }
                    if (const auto* Mode = NarrativeNode->GetNodeInfoAs<UNarrativeInteractionModeNodeInfo>(); Mode && Mode->bEnabledInEditor)
                    {
                        FString Diagnostic;
                        if (!Mode->Validate(Definition, Diagnostic)) { MessageLog.Error(*FString::Printf(TEXT("@@: %s"), *Diagnostic), Node); }
                    }
                }
            }
        }
    }
    DialogueClass->RuntimeGraph = FNarrativeEditorUtils::BuildRuntimeGraph(SourceGraph, DialogueClass);
    if (!DialogueClass->RuntimeGraph)
    {
        MessageLog.Error(TEXT("Dialogue runtime graph could not be compiled. Check the entry node and connections."));
    }
}

void FDialogueCompilerContext::PreCompile()
{
    FKismetCompilerContext::PreCompile();
    SequenceNodesToValidate.Reset();

    UDialogueBlueprint* DialogueBP = Cast<UDialogueBlueprint>(Blueprint);
    if (!DialogueBP)
    {
        return;
    }

    UEdGraph* DialogueGraph = nullptr;

    for (UEdGraph* Graph : DialogueBP->UbergraphPages)
    {
        if (Graph && Graph->GetFName() == UDialogueBlueprint::DialogueGraphName)
        {
            DialogueGraph = Graph;
            break;
        }
    }

    if (!DialogueGraph)
    {
        return;
    }

    UNarrativeStartGraphNode* StartNode = nullptr;

    for (UEdGraphNode* Node : DialogueGraph->Nodes)
    {
        if (StartNode)
        {
            break;
        }

        StartNode = Cast<UNarrativeStartGraphNode>(Node);
    }

    if (!StartNode)
    {
        MessageLog.Error(TEXT("This graph is missing a starting node."));
        return;
    }

    TArray<FDialogueLine> DialogueLines;
    TArray<UNarrativeConditionalStartNode*> ConditionalStarts;
    TSet<FName> StartNames;
    TSet<FGuid> StartIds;
    TMap<int32, FName> AutoPriorities;
    for (UEdGraphNode* Node : DialogueGraph->Nodes)
    {
        auto* Named = Cast<UNarrativeConditionalStartNode>(Node);
        if (!Named) { continue; }
        ConditionalStarts.Add(Named);
        const auto* Info = Named->GetNodeInfoAs<UNarrativeConditionalStartInfo>();
        if (!Info || !Info->StartId.IsValid() || Info->StartName.IsNone())
        {
            MessageLog.Error(TEXT("@@: Conditional Start requires a name and a valid identity."), Named);
            continue;
        }
        if (StartIds.Contains(Info->StartId) || StartNames.Contains(Info->StartName))
        { MessageLog.Error(TEXT("@@: Conditional Start name or identity is duplicated."), Named); }
        StartIds.Add(Info->StartId);
        StartNames.Add(Info->StartName);
        FString Diagnostic;
        if (!Info->EnterConditions.Validate(Diagnostic))
        { MessageLog.Error(*FString::Printf(TEXT("@@: %s"), *Diagnostic), Named); }
        if (!Info->bIncludeInAuto) { continue; }
        if (!Info->EnterConditions.HasConditions())
        { MessageLog.Error(TEXT("@@: Auto Start requires at least one enter condition."), Named); }
        if (const FName* Conflict = AutoPriorities.Find(Info->Priority))
        {
            MessageLog.Error(*FString::Printf(TEXT("@@: Auto Start '%s' shares priority %d with '%s'."),
                *Info->StartName.ToString(), Info->Priority, *Conflict->ToString()), Named);
        }
        else { AutoPriorities.Add(Info->Priority, Info->StartName); }
    }
    TSet<const UEdGraphNode*> ValidatedNodes;
    FRPGGraphTerminationValidator Validator(
        MessageLog,
        [this](const TSet<UEdGraphNode*>& CycleNodes)
        {
            return EvaluateDialogueCycle(CycleNodes);
        },
        [&](const UEdGraphNode* CurrentNode)
        {
            if (ValidatedNodes.Contains(CurrentNode)) { return; }
            ValidatedNodes.Add(CurrentNode);
            const UNarrativeGraphNodeBase* NarrativeNode = Cast<UNarrativeGraphNodeBase>(CurrentNode);
            if (!NarrativeNode)
            {
                return;
            }

            if (IDialogueVariableParsable* Parsable = Cast<IDialogueVariableParsable>(NarrativeNode->GetNarrativeNodeInfo()))
            {
                Parsable->GetDialogueLinesForVariableParsing(DialogueLines);
            }
            if (const auto* UI = Cast<UNarrativeShowUINodeInfo>(NarrativeNode->GetNarrativeNodeInfo()))
            {
                FString Diagnostic;
                if (UI->bEnabledInEditor && !UI->ValidatePresentation(Diagnostic))
                { MessageLog.Error(*FString::Printf(TEXT("@@: %s"), *Diagnostic), CurrentNode); }
            }
            if (const auto* Move = Cast<UNarrativeMoveSpeakerNodeInfo>(NarrativeNode->GetNarrativeNodeInfo()))
            {
                FString Diagnostic;
                if (Move->bEnabledInEditor && !Move->Movement.Validate(Diagnostic))
                { MessageLog.Error(*FString::Printf(TEXT("@@: %s"), *Diagnostic), CurrentNode); }
            }
            if (const auto* Grant = Cast<UNarrativeGrantQuestNodeInfo>(NarrativeNode->GetNarrativeNodeInfo());
                Grant && Grant->bEnabledInEditor && Grant->QuestId.GetIdType() != TEXT("Quest"))
            {
                MessageLog.Error(TEXT("@@: Grant Quest requires a Quest ID such as q0000."), CurrentNode);
            }
            if (const auto* QTE = Cast<UNarrativeQTENodeInfo>(NarrativeNode->GetNarrativeNodeInfo()))
            {
                FString Diagnostic;
                if (QTE->bEnabledInEditor && !QTE->ValidateQTE(Diagnostic))
                { MessageLog.Error(*FString::Printf(TEXT("@@: %s"), *Diagnostic), CurrentNode); }
            }
            if (const auto* Cutscene = Cast<UNarrativeCutsceneNodeInfo>(NarrativeNode->GetNarrativeNodeInfo()))
            {
                FString Diagnostic;
                FDialogueSequenceMarkPlan Plan;
                if (!Cutscene->bEnabledInEditor) { return; }
                if (!Cutscene->ResolveMarkPlan(Plan, Diagnostic))
                {
                    MessageLog.Error(*FString::Printf(TEXT("@@: %s"), *Diagnostic), CurrentNode);
                    return;
                }
                if (Plan.bUnnotifiedCycle)
                {
                    MessageLog.Warning(TEXT("@@: Mark jumps loop without Advance Dialogue on Reach; this node waits until cancelled."),
                        CurrentNode);
                }
                if (!Cutscene->GetSpeakerSlotNames().IsEmpty()) { SequenceNodesToValidate.Add(CurrentNode); }
            }
        });

    Validator.Validate(DialogueGraph, StartNode);
    for (UNarrativeConditionalStartNode* Named : ConditionalStarts)
    {
        if (!ValidatedNodes.Contains(Named)) { Validator.Validate(DialogueGraph, Named); }
    }

    TSet<FName> VariableNames;

    for (const FDialogueLine& Line : DialogueLines)
    {
        FDialogueLine::ExtractDialogueVariableNames(Line.DialogueText, VariableNames);
    }

    ValidateVariableParsingFunctionFullyMatch(VariableNames);
}

bool FDialogueCompilerContext::EvaluateDialogueCycle(const TSet<UEdGraphNode*>& CycleNodes) const
{
    bool bHasBranchNode = false;
    bool bHasPlayerOptionsNode = false;
    bool bHasExit = false;

    for (UEdGraphNode* Node : CycleNodes)
    {
        if (!Node)
        {
            continue;
        }

        if (Node->IsA<UNarrativeBranchNode>())
        {
            bHasBranchNode = true;
        }

        if (Node->IsA<UNarrativePlayerOptionsNode>() || Node->IsA<UNarrativeQTENode>())
        {
            bHasPlayerOptionsNode = true;
        }

        if (bHasPlayerOptionsNode || bHasBranchNode)
        {
            if (DoesNodeHaveExitFromCycle(Node, CycleNodes))
            {
                bHasExit = true;
            }
        }
    }

    return bHasExit;
}

bool FDialogueCompilerContext::DoesNodeHaveExitFromCycle(UEdGraphNode* PlayerOptionsNode, const TSet<UEdGraphNode*>& CycleNodes) const
{
    if (!PlayerOptionsNode)
    {
        return false;
    }

    for (UEdGraphPin* Pin : PlayerOptionsNode->Pins)
    {
        if (Pin->Direction != EGPD_Output)
        {
            continue;
        }

        if (Pin->LinkedTo.IsEmpty())
        {
            return true;
        }

        for (UEdGraphPin* LinkedPin : Pin->LinkedTo)
        {
            TArray<UEdGraphNode*> OutNextNodes;
            FRPGGraphEditorUtils::ResolveLinkedNodesIgnoringKnot(LinkedPin, OutNextNodes); 
            if (!OutNextNodes.IsEmpty() && !CycleNodes.Contains(OutNextNodes.Top()))
            {
                return true;
            }
        }
    }

    return false;
}

void FDialogueCompilerContext::ValidateVariableParsingFunctionFullyMatch(const TSet<FName>& VariableNames) const
{
    if (VariableNames.IsEmpty())
    {
        return;
    }
    
    FName FunctionName = GET_FUNCTION_NAME_CHECKED(UDialogue, GetDialogueVariable);
    UEdGraph* FunctionGraph = FRPGGraphEditorUtils::GetGraphByName(Blueprint, FunctionName);
    if (!FunctionGraph)
    {
        MessageLog.Error(*FString::Printf(TEXT("This dialogue defines the dialogue variables in the dialogue lines, need to override %s."), *FunctionName.ToString()));
        return;
    }

    UEdGraphPin* VarNamePin = nullptr;
    UK2Node_SwitchName* SwitchNode = nullptr;

    for (UEdGraphNode* Node : FunctionGraph->Nodes)
    {
        UK2Node_FunctionEntry* EntryNode = Cast<UK2Node_FunctionEntry>(Node);
        if (!EntryNode)
        {
            continue;
        }
        
        VarNamePin = EntryNode->FindPinByPredicate([](UEdGraphPin* InPin)
            {
                return InPin && InPin->PinType.PinCategory == UEdGraphSchema_K2::PC_Name;
            });

        if (!VarNamePin)
        {
            MessageLog.Error(TEXT("@@ is missing variable name pin."), EntryNode);
            return;
        }
        
        TArray<UEdGraphNode*> RealLinkedNodes;
        FRPGGraphEditorUtils::GetRealLinkedNodes(VarNamePin, RealLinkedNodes);
        for (UEdGraphNode* LinkedNode : RealLinkedNodes)
        {
            SwitchNode = Cast<UK2Node_SwitchName>(LinkedNode);
            if (SwitchNode)
            {
                break;
            }
        }
    }

    if (!SwitchNode)
    {
        MessageLog.Error(TEXT("@@ should link to a switch node."), VarNamePin);
        return;
    }

    TSet<FName> Cases;

    for (UEdGraphPin* Pin : SwitchNode->Pins)
    {
        if (!Pin || Pin->Direction != EGPD_Output || Pin->PinType.PinCategory != UEdGraphSchema_K2::PC_Exec)
        {
            continue;
        }

        if (Pin->PinName == UEdGraphSchema_K2::PN_Then ||
            Pin->PinName == UEdGraphSchema_K2::PN_Execute ||
            Pin->PinName == TEXT("Default"))
        {
            continue;
        }

        FName CaseName = Pin->PinName;

        if (CaseName.IsNone() && !Pin->PinFriendlyName.IsEmpty())
        {
            CaseName = FName(*Pin->PinFriendlyName.ToString());
        }

        if (!CaseName.IsNone())
        {
            Cases.Add(CaseName);
        }
    }

    TSet<FName> MissingCases = VariableNames.Difference(Cases);
    for (const FName& Missing : MissingCases)
    {
        MessageLog.Error(*FString::Printf(TEXT("@@ is missing case: %s"), *Missing.ToString()), SwitchNode);
    }
}

bool FDialogueCompiler::CanCompile(const UBlueprint* Blueprint)
{
    if (!Blueprint)
    {
        return false;
    }

    if (Blueprint->ParentClass && Blueprint->ParentClass->IsChildOf(UDialogue::StaticClass()))
    {
        return true;
    }

    return false;
}

void FDialogueCompiler::Compile(UBlueprint* Blueprint, const FKismetCompilerOptions& CompileOptions, FCompilerResultsLog& Results)
{
    if (UDialogueBlueprint* DialogueBP = Cast<UDialogueBlueprint>(Blueprint))
    {
        TSharedPtr<FKismetCompilerContext> Compiler = MakeShareable(
            new FDialogueCompilerContext(DialogueBP, Results, CompileOptions)
        );

        Compiler->Compile();
    }
    else
    {
        Results.Error(TEXT("Tried to compile a non-Dialogue Blueprint with Dialogue compiler."));
    }
}

bool FDialogueCompiler::GetBlueprintTypesForClass(UClass* ParentClass, UClass*& OutBlueprintClass, UClass*& OutBlueprintGeneratedClass) const
{
    if (ParentClass && ParentClass->IsChildOf(UDialogue::StaticClass()))
    {
        OutBlueprintClass = UDialogueBlueprint::StaticClass();
        OutBlueprintGeneratedClass = UDialogueBlueprintGeneratedClass::StaticClass();
        return true;
    }

    return false;
}
