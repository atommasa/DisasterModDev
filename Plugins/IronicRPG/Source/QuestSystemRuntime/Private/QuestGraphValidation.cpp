// Copyright Ironic Studio. All Rights Reserved.
#include "QuestGraphValidation.h"
#include "QuestGraph.h"
#include "QuestObjective.h"
#include "Narrative/Dialogue.h"

bool QuestRuntime::ValidateGraph(const UQuestGraph* Graph, TMap<FGuid, int32>& Indices, FString& Diagnostic)
{
	Indices.Reset();
	auto Reject = [&Diagnostic](const TCHAR* Reason) { Diagnostic = Reason; return false; };
	if (!Graph || Graph->Nodes.IsEmpty()) { return Reject(TEXT("Quest has no compiled graph. Compile and save its Blueprint.")); }
	int32 Starts = 0;
	for (int32 Index = 0; Index < Graph->Nodes.Num(); ++Index)
	{
		const auto& Node = Graph->Nodes[Index];
		if (!Node.NodeGuid.IsValid() || Indices.Contains(Node.NodeGuid)) { return Reject(TEXT("Quest has invalid or duplicated node ids.")); }
		if (Node.NodeType != EQuestNodeType::Start && Node.NodeType != EQuestNodeType::End &&
			Node.NodeType != EQuestNodeType::ObjectiveGroup && Node.NodeType != EQuestNodeType::PlayDialogue)
		{ return Reject(TEXT("Quest has an unsupported node type.")); }
		Starts += Node.NodeType == EQuestNodeType::Start ? 1 : 0;
		Indices.Add(Node.NodeGuid, Index);
	}
	const auto* EntryIndex = Indices.Find(Graph->EntryNodeGuid);
	if (Starts != 1 || !EntryIndex || Graph->Nodes[*EntryIndex].NodeType != EQuestNodeType::Start)
	{ return Reject(TEXT("Quest requires exactly one Start matching its entry id.")); }
	TArray<TArray<int32>> Edges; Edges.SetNum(Graph->Nodes.Num());
	TArray<int32> Incoming; Incoming.Init(0, Graph->Nodes.Num());
	for (int32 Index = 0; Index < Graph->Nodes.Num(); ++Index)
	{
		const auto& Node = Graph->Nodes[Index];
		if (Node.NodeType == EQuestNodeType::End && Node.EndResult != EQuestResult::Succeeded && Node.EndResult != EQuestResult::Failed)
		{ return Reject(TEXT("Quest End has an invalid result.")); }
		TSet<EQuestFlowOutput> Ports;
		auto AddEdge = [&](EQuestFlowOutput Port, FGuid Target)
		{
			const bool bValidPort = Node.NodeType == EQuestNodeType::Start ? Port == EQuestFlowOutput::Next :
				(Node.NodeType == EQuestNodeType::ObjectiveGroup && (Port == EQuestFlowOutput::Succeeded || Port == EQuestFlowOutput::Failed)) ||
				(Node.NodeType == EQuestNodeType::PlayDialogue && (Port == EQuestFlowOutput::Next || Port == EQuestFlowOutput::Failed));
			const int32* TargetIndex = Indices.Find(Target);
			if (!bValidPort || Ports.Contains(Port) || !TargetIndex || Graph->Nodes[*TargetIndex].NodeType == EQuestNodeType::Start)
			{ return false; }
			Ports.Add(Port); Edges[Index].Add(*TargetIndex); ++Incoming[*TargetIndex]; return true;
		};
		for (const auto& Transition : Node.Transitions)
		{
			if (!AddEdge(Transition.Output, Transition.TargetNodeGuid)) { return Reject(TEXT("Quest has an invalid or duplicate result route.")); }
		}
		if (Node.NodeType == EQuestNodeType::Start && Node.NextNodeGuid.IsValid())
		{
			if (Node.Transitions.IsEmpty())
			{ if (!AddEdge(EQuestFlowOutput::Next, Node.NextNodeGuid)) { return Reject(TEXT("Quest has an invalid legacy Start route.")); } }
			else if (Node.Transitions[0].TargetNodeGuid != Node.NextNodeGuid)
			{ return Reject(TEXT("Quest Start routes disagree.")); }
		}
	}
	TArray<int32> Ready;
	for (int32 Index = 0; Index < Incoming.Num(); ++Index) { if (!Incoming[Index]) { Ready.Add(Index); } }
	for (int32 Cursor = 0; Cursor < Ready.Num(); ++Cursor)
	{ for (int32 Target : Edges[Ready[Cursor]]) { if (--Incoming[Target] == 0) { Ready.Add(Target); } } }
	if (Ready.Num() != Graph->Nodes.Num()) { return Reject(TEXT("Quest graph contains a cycle.")); }
	TSet<int32> Reachable;
	TSet<FGuid> ObjectiveIds;
	TArray<int32> Pending{ *EntryIndex };
	for (int32 Cursor = 0; Cursor < Pending.Num(); ++Cursor)
	{
		const int32 Index = Pending[Cursor];
		if (Reachable.Contains(Index)) { continue; }
		Reachable.Add(Index);
		const auto& Node = Graph->Nodes[Index];
		const int32 ExpectedEdges = Node.NodeType == EQuestNodeType::Start ? 1 : Node.NodeType == EQuestNodeType::ObjectiveGroup ? 2 : 0;
		if (Node.NodeType == EQuestNodeType::PlayDialogue)
		{
			if (!Node.DialogueClass || Node.DialogueClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists))
			{ return Reject(TEXT("Quest Play Dialogue requires a concrete Dialogue class.")); }
			if (!Node.Transitions.ContainsByPredicate([](const auto& Edge) { return Edge.Output == EQuestFlowOutput::Next; }))
			{ return Reject(TEXT("Quest Play Dialogue requires a Completed route.")); }
		}
		else if (Edges[Index].Num() != ExpectedEdges) { return Reject(TEXT("Quest draft has missing result routes.")); }
		if (Node.NodeType == EQuestNodeType::ObjectiveGroup)
		{
			bool bRequired = false;
			for (const UQuestObjective* Goal : Node.Objectives)
			{
				if (!IsValid(Goal) || !Goal->IsIn(Graph) || Goal->IsExecutionInstance() ||
					Goal->GetClass()->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists))
				{ return Reject(TEXT("Quest stage requires valid concrete Objective definitions.")); }
				if (!Goal->ObjectiveId.IsValid() || ObjectiveIds.Contains(Goal->ObjectiveId))
				{ return Reject(TEXT("Quest has invalid or duplicated Objective ids.")); }
				if (Goal->Requirement != EQuestObjectiveRequirement::Required && Goal->Requirement != EQuestObjectiveRequirement::Optional)
				{ return Reject(TEXT("Quest Objective has an invalid requirement.")); }
				ObjectiveIds.Add(Goal->ObjectiveId);
				if (!Goal->ValidateDefinition(Diagnostic)) { return false; }
				bRequired |= Goal->Requirement == EQuestObjectiveRequirement::Required;
			}
			if (!bRequired) { return Reject(TEXT("Quest stage requires at least one Required Objective.")); }
		}
		Pending.Append(Edges[Index]);
	}
	return true;
}
