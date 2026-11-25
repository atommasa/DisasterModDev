// Copyright Ironic Studio. All Rights Reserved.
#include "Assets/NarrativeAssetEditorApp.h"
#include "NarrativeAsset.h"
#include "NarrativeGraphSchema.h"
#include "NarrativeEditorUtils.h"
#include "NarrativeTextParser.h"
#include "Nodes/NarrativeDialogueNode.h"
#include "Nodes/NarrativePlayerOptionsNode.h"
#include "Nodes/NarrativeNodeKnot.h"
#include "Nodes/NarrativeConditionalStartNode.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "GraphEditor.h"

UNarrativeBlueprintBase* NarrativeAssetEditorApp::GetNarrativeAsset() const { return Cast<UNarrativeBlueprintBase>(GetBlueprintObj()); }
FName NarrativeAssetEditorApp::GetMainGraphName() const { return UDialogueBlueprint::DialogueGraphName; }
FName NarrativeAssetEditorApp::GetEventGraphName() const { return UDialogueBlueprint::DialogueEventGraphName; }
TSubclassOf<UEdGraphSchema> NarrativeAssetEditorApp::GetMainGraphSchema() const { return UNarrativeGraphSchema::StaticClass(); }

void NarrativeAssetEditorApp::OnGraphAssetOpened()
{
	if (auto* Asset = GetNarrativeAsset())
	{
		const TWeakPtr<NarrativeAssetEditorApp> Weak = SharedThis(this);
		Asset->SetPreSaveListener([Weak]() { if (const auto App = Weak.Pin()) { App->UpdateWorkingAssetFromGraph(); } });
		FKismetEditorUtilities::CompileBlueprint(Asset);
	}
}

void NarrativeAssetEditorApp::OnGraphAssetClosing()
{
	if (auto* Asset = GetNarrativeAsset())
	{
		UpdateWorkingAssetFromGraph();
		Asset->SetPreSaveListener(nullptr);
		Asset->MarkPackageDirty();
	}
}

void NarrativeAssetEditorApp::UpdateWorkingAssetFromGraph()
{
	if (auto* Asset = GetNarrativeAsset(); Asset && GetWorkingGraph())
	{ Asset->Graph = FNarrativeEditorUtils::BuildRuntimeGraph(GetWorkingGraph(), Asset); }
}

UObject* NarrativeAssetEditorApp::GetNodeDetailsObject(UEdGraphNode* Node) const
{
	return (Node && Node->IsA<UNarrativeConditionalStartNode>()) || FNarrativeEditorUtils::CanDisableNode(Node) ?
		FNarrativeEditorUtils::GetNodeInfo(Node) : nullptr;
}

void NarrativeAssetEditorApp::OnGraphNodePropertiesChanged(URPGGraphNodeBase* Node)
{
	if (auto* Options = Cast<UNarrativePlayerOptionsNode>(Node)) { Options->Modify(); Options->SyncPin(); }
}



bool NarrativeAssetEditorApp::CanPasteDomainText(const FString& Text) const { return NarrativeTextParser::CanParseFromText(Text); }
void NarrativeAssetEditorApp::PasteDomainText(UEdGraph* Graph, const FString& Text, const FVector2D& Location)
{ PasteDialogueTextAsNodes(Graph, Text, Location); }

void NarrativeAssetEditorApp::PasteDialogueTextAsNodes(UEdGraph* Graph, const FString& DialogueText, const FVector2D& PasteLocation) const
{
    TArray<FParsedDialogueLine> DialogueLines = NarrativeTextParser::ParseFromText(DialogueText);

    if (DialogueLines.IsEmpty())
    {
        return;
    }

	UDialogueBlueprint* DialogueBlueprint = Cast<UDialogueBlueprint>(Graph->GetOuter());
	if (!DialogueBlueprint)
	{
		return;
	}

    UDialogue* Dialogue = Cast<UDialogue>(DialogueBlueprint->GeneratedClass->GetDefaultObject());
    if (!Dialogue)
    {
        return;
    }

    const float NodeSpacingX = 300.0f;

    TArray<UNarrativeDialogueNode*> Nodes;
    FVector2D CurrentLocation = PasteLocation;

    // Create Nodes
    for (const FParsedDialogueLine& DialogueLine : DialogueLines)
    {
		// Create a new node
        UNarrativeDialogueNode* DialogueGraphNode = NewObject<UNarrativeDialogueNode>(Graph);
        DialogueGraphNode->CreateNewGuid();
        DialogueGraphNode->NodePosX = CurrentLocation.X;
        DialogueGraphNode->NodePosY = CurrentLocation.Y;

		// Create Node Info
        auto* NodeInfo = NewObject<UNarrativeDialogueNodeInfo>(DialogueGraphNode);
        NodeInfo->DialogueLine.DialogueText = FText::FromString(DialogueLine.Dialogue);
		NodeInfo->SpeakerName = FText::FromString(DialogueLine.Speaker);

        DialogueGraphNode->SetNodeInfoObject(NodeInfo);

        DialogueGraphNode->CreateRPGGraphPin(EGPD_Input, TEXT("In"));
        DialogueGraphNode->CreateRPGGraphPin(EGPD_Output, TEXT("Out"));

        Graph->Modify();
        Graph->AddNode(DialogueGraphNode, true, true);

        Nodes.Add(DialogueGraphNode);

        CurrentLocation.X += NodeSpacingX;
    }
    
	// Connect Nodes
    for (int32 i = 0; i < Nodes.Num(); i++)
    {
        UNarrativeDialogueNode* FromNodePtr = nullptr;
        UNarrativeDialogueNode* ToNodePtr = nullptr;

        if (Nodes.IsValidIndex(i + 1))
        {
            FromNodePtr = Nodes[i + 1];
            ToNodePtr = Nodes[i];
        }

        if (FromNodePtr && ToNodePtr)
        {
            UEdGraphPin* OutPin = (FromNodePtr)->FindPin(TEXT("In"));
            UEdGraphPin* InPin = (ToNodePtr)->FindPin(TEXT("Out"));

            if (OutPin && InPin)
            {
                OutPin->PinName = TEXT("");
                OutPin->Modify();
                InPin->PinName = TEXT("");
                InPin->Modify();

                OutPin->MakeLinkTo(InPin);
            }
        }
    }

    if (GetWorkingGraphUI().IsValid())
    {
        GetWorkingGraphUI()->NotifyGraphChanged();
    }
}

