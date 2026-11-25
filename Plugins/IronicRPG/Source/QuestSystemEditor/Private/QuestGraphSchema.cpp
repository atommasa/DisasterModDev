// Copyright Ironic Studio. All Rights Reserved.
#include "QuestGraphSchema.h"
#include "Nodes/QuestGraphNode.h"
#include "Nodes/RPGGraphNodeKnot.h"
#include "Kismet2/BlueprintEditorUtils.h"

void UQuestGraphSchema::GetGraphContextActions(FGraphContextMenuBuilder& Builder) const
{
	const FText Category = NSLOCTEXT("QuestEditor", "FlowCategory", "Quest Flow");
	Builder.AddAction(MakeShared<FRPGNewNodeAction>(Category,
		NSLOCTEXT("QuestEditor", "AddGroup", "Objective Group"),
		NSLOCTEXT("QuestEditor", "AddGroupTip", "Define a Quest stage with Required and Optional Objectives in Details. "
			"Connect Succeeded and Failed to choose the next stage or Quest result."), UQuestObjectiveGroupGraphNode::StaticClass()));
	Builder.AddAction(MakeShared<FRPGNewNodeAction>(Category,
		NSLOCTEXT("QuestEditor", "AddPlayDialogue", "Play Dialogue"),
		NSLOCTEXT("QuestEditor", "AddPlayDialogueTip", "Play a Dialogue from Auto, Default or a named Start. "
			"Continue on Completed when this playback finishes normally. Failed can handle rejection, cancellation or playback errors."),
		UQuestPlayDialogueGraphNode::StaticClass()));
	Builder.AddAction(MakeShared<FRPGNewNodeAction>(Category,
		NSLOCTEXT("QuestEditor", "AddEnd", "Quest End"),
		NSLOCTEXT("QuestEditor", "AddEndTip", "Mark the end of this Quest graph path."),
		UQuestEndGraphNode::StaticClass()));
	Builder.AddAction(MakeShared<FRPGNewNodeAction>(Category,
		NSLOCTEXT("QuestEditor", "AddReroute", "Reroute"),
		NSLOCTEXT("QuestEditor", "AddRerouteTip", "Organize Quest graph connections without adding an executable Quest step."),
		URPGGraphNodeKnot::StaticClass()));
}

void UQuestGraphSchema::CreateDefaultNodesForGraph(UEdGraph& Graph) const
{
	auto* Start = NewObject<UQuestStartGraphNode>(&Graph, NAME_None, RF_Transactional);
	Start->CreateNewGuid();
	Start->AllocateDefaultPins();
	Graph.AddNode(Start, false, false);
}

bool UQuestGraphSchema::SupportsNodeClass(const UClass* Class) const
{
	return Class && (Class->IsChildOf(UQuestGraphNode::StaticClass()) || Class == URPGGraphNodeKnot::StaticClass());
}

const FPinConnectionResponse UQuestGraphSchema::CanCreateConnection(const UEdGraphPin* A, const UEdGraphPin* B) const
{
	auto Reject = [](const TCHAR* Reason) { return FPinConnectionResponse(CONNECT_RESPONSE_DISALLOW, Reason); };
	if (!A || !B || !A->GetOwningNode() || !B->GetOwningNode()) { return Reject(TEXT("Invalid Quest pin.")); }
	const auto* Source = A->GetOwningNode(); const auto* Target = B->GetOwningNode();
	if (Source->GetGraph() != Target->GetGraph() || !SupportsNodeClass(Source->GetClass()) || !SupportsNodeClass(Target->GetClass()))
	{ return Reject(TEXT("Connect nodes within the same Quest graph.")); }
	if (Source == Target || A->Direction == B->Direction) { return Reject(TEXT("Connect an output to another node's input.")); }
	const auto* Output = A->Direction == EGPD_Output ? A : B;
	const auto* Input = A->Direction == EGPD_Input ? A : B;
	TArray<const UEdGraphNode*> Pending{ Input->GetOwningNode() };
	TSet<const UEdGraphNode*> Seen;
	for (int32 Index = 0; Index < Pending.Num(); ++Index)
	{
		const auto* Node = Pending[Index];
		if (Node == Output->GetOwningNode()) { return Reject(TEXT("Quest flow cannot contain a cycle, including through Reroutes.")); }
		if (!Node || Seen.Contains(Node)) { continue; }
		Seen.Add(Node);
		for (const auto* Pin : Node->Pins)
		{
			if (Pin && Pin->Direction == EGPD_Output)
			{ for (const auto* Link : Pin->LinkedTo) { if (Link) { Pending.Add(Link->GetOwningNode()); } } }
		}
	}
	if (Output->LinkedTo.Num() && !Output->LinkedTo.Contains(Input))
	{
		return FPinConnectionResponse(Output == A ? CONNECT_RESPONSE_BREAK_OTHERS_A : CONNECT_RESPONSE_BREAK_OTHERS_B,
			TEXT("Replace output connection."));
	}
	return FPinConnectionResponse(CONNECT_RESPONSE_MAKE, TEXT("Connect Quest flow."));
}

bool UQuestGraphSchema::TryCreateConnection(UEdGraphPin* A, UEdGraphPin* B) const
{
	// Use physical pin directions, including Reroutes, so Reroutes preserve fan-in, single-output and cycle rules.
	const bool bConnected = UEdGraphSchema::TryCreateConnection(A, B);
	if (bConnected)
	{
		if (auto* Blueprint = FBlueprintEditorUtils::FindBlueprintForNode(A->GetOwningNode()))
		{ FBlueprintEditorUtils::MarkBlueprintAsModified(Blueprint); Blueprint->MarkPackageDirty(); }
	}
	return bConnected;
}
