// Copyright Ironic Studio. All Rights Reserved.
#include "Blueprints/QuestBlueprintCompiler.h"
#include "Compiler/RPGGraphCompiler.h"
#include "RPGGraphEditorUtils.h"
#include "Nodes/QuestGraphNode.h"
#include "QuestGraphSchema.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Quest.h"
#include "Narrative/Dialogue.h"
#include "EdGraphSchema_K2.h"
#include "Nodes/RPGGraphNodeKnot.h"

namespace QuestCompiler
{
	bool BuildPlan(UBlueprint* Blueprint, FRPGGraphCompilationPlan& Plan, FString& Diagnostic)
	{
		auto Reject = [&Diagnostic](const TCHAR* Reason) { Diagnostic = Reason; return false; };
		if (!Blueprint || !Blueprint->ParentClass || !Blueprint->ParentClass->IsChildOf(UQuest::StaticClass()))
		{ return Reject(TEXT("Quest requires a UQuest parent class.")); }
		UEdGraph* Graph = FRPGGraphEditorUtils::GetGraphByName(Blueprint, UQuestBlueprint::QuestGraphName);
		if (!Graph || !Graph->GetSchema()->IsA<UQuestGraphSchema>())
		{ return Reject(TEXT("Quest requires a QuestGraph with the Quest schema.")); }
		FRPGGraphCompilePolicy Policy;
		Policy.IsExecutable = [](const UEdGraphNode* Node) { return Node->IsA<UQuestGraphNode>(); };
		Policy.IsEntry = [](const UEdGraphNode* Node) { return Node->IsA<UQuestStartGraphNode>(); };
		Policy.bAllowMultipleInputs = false; // One input pin per node; that pin may have multiple incoming edges.
		if (!FRPGGraphCompiler::BuildTopology(Graph, Policy, Plan, Diagnostic)) { return false; }
		TSet<FGuid> ObjectiveIds;
		for (const auto& Node : Plan.Nodes)
		{
			const auto* Source = CastChecked<UQuestGraphNode>(Node.Source);
			const auto Type = Source->GetQuestNodeType();
			const int32 Outputs = Type == EQuestNodeType::Start ? 1 : (Type == EQuestNodeType::ObjectiveGroup || Type == EQuestNodeType::PlayDialogue ? 2 : 0);
			if (!Source->GetNodeInfoAs<UQuestNodeInfo>() || Node.Inputs.Num() != (Type == EQuestNodeType::Start ? 0 : 1) ||
				Node.Outputs.Num() != Outputs) { return Reject(TEXT("Quest node has an invalid payload or pin layout.")); }
			if (Type == EQuestNodeType::End)
			{
				const auto* End = Source->GetNodeInfoAs<UQuestEndNodeInfo>();
				// Compile-on-load can run before the source End's PostLoad upgrades its original Notes-only payload.
				const bool bLegacy = Source->GetNodeInfoObject()->GetClass() == UQuestNodeInfo::StaticClass();
				if ((!End && !bLegacy) || (End && End->Result != EQuestResult::Succeeded && End->Result != EQuestResult::Failed))
				{ return Reject(TEXT("Quest End requires a valid result.")); }
			}
			if (Type == EQuestNodeType::PlayDialogue)
			{
				if (!Source->GetNodeInfoAs<UQuestPlayDialogueNodeInfo>() ||
					Node.Outputs[0]->PinName != TEXT("Completed") || Node.Outputs[1]->PinName != TEXT("Failed"))
				{ return Reject(TEXT("Play Dialogue requires Completed and Failed outputs and its own payload.")); }
			}
			if (Type != EQuestNodeType::ObjectiveGroup) { continue; }
			const auto* Info = Source->GetNodeInfoAs<UQuestObjectiveGroupNodeInfo>();
			if (!Info || Node.Outputs[0]->PinName != TEXT("Succeeded") || Node.Outputs[1]->PinName != TEXT("Failed"))
			{ return Reject(TEXT("Objective Group requires Succeeded and Failed outputs and its own payload.")); }
			for (const UQuestObjective* Objective : Info->Objectives)
			{
				if (!Objective) { continue; } // Empty rows remain editable drafts.
				if (Objective->IsExecutionInstance() || Objective->GetOuter() != Info ||
					Objective->GetClass()->HasAnyClassFlags(CLASS_Abstract | CLASS_NewerVersionExists))
				{ return Reject(TEXT("Quest Objectives must be concrete definition instances owned by their Group.")); }
				if (!Objective->ObjectiveId.IsValid() || ObjectiveIds.Contains(Objective->ObjectiveId))
				{ return Reject(TEXT("Quest Objective id is invalid or duplicated.")); }
				if (Objective->Requirement != EQuestObjectiveRequirement::Required && Objective->Requirement != EQuestObjectiveRequirement::Optional)
				{ return Reject(TEXT("Quest Objective has an invalid requirement.")); }
				ObjectiveIds.Add(Objective->ObjectiveId);
				FString ObjectiveDiagnostic;
				if (!Objective->ValidateDefinition(ObjectiveDiagnostic)) { return Reject(*ObjectiveDiagnostic); }
			}
		}
		// Validate the physical graph as well: bypassed Schema calls and Reroutes must obey the same rules.
		TMap<const UEdGraphNode*, int32> Incoming;
		for (const UEdGraphNode* Node : Graph->Nodes)
		{
			if (!Node || (!Node->IsA<UQuestGraphNode>() && Node->GetClass() != URPGGraphNodeKnot::StaticClass()))
			{ return Reject(TEXT("Quest contains an unsupported node.")); }
			Incoming.Add(Node, 0);
		}
		for (const UEdGraphNode* Node : Graph->Nodes)
		{
			for (const auto* Pin : Node->Pins)
			{
				if (!Pin || (Pin->Direction == EGPD_Output && Pin->LinkedTo.Num() > 1))
				{ return Reject(TEXT("Each Quest output accepts at most one connection.")); }
				TSet<const UEdGraphPin*> LinkedPins;
				for (const auto* Link : Pin->LinkedTo)
				{
					if (!Link || LinkedPins.Contains(Link) || !Incoming.Contains(Link->GetOwningNode()) || Link->Direction == Pin->Direction ||
						!Link->LinkedTo.Contains(Pin)) { return Reject(TEXT("Quest contains an invalid connection.")); }
					LinkedPins.Add(Link);
					if (Pin->Direction == EGPD_Output) { ++Incoming.FindChecked(Link->GetOwningNode()); }
				}
			}
		}
		TArray<const UEdGraphNode*> Ready;
		for (const auto& Pair : Incoming) { if (Pair.Value == 0) { Ready.Add(Pair.Key); } }
		for (int32 Index = 0; Index < Ready.Num(); ++Index)
		{
			for (const auto* Pin : Ready[Index]->Pins)
			{
				if (Pin->Direction != EGPD_Output) { continue; }
				for (const auto* Link : Pin->LinkedTo)
				{ if (--Incoming.FindChecked(Link->GetOwningNode()) == 0) { Ready.Add(Link->GetOwningNode()); } }
			}
		}
		if (Ready.Num() != Incoming.Num()) { return Reject(TEXT("Quest flow cannot contain cycles, including disconnected Reroutes.")); }
		return true;
	}

	bool IsComplete(const FRPGGraphCompilationPlan& Plan, FCompilerResultsLog* Log = nullptr)
	{
		bool bComplete = true;
		TSet<const UEdGraphNode*> Seen;
		TArray<const UEdGraphNode*> Pending{ Plan.Entries[0] };
		for (int32 Index = 0; Index < Pending.Num(); ++Index)
		{
			const auto* Node = Pending[Index];
			if (Seen.Contains(Node)) { continue; }
			Seen.Add(Node);
			const auto* Source = CastChecked<UQuestGraphNode>(Node);
			const auto* Dialogue = Source->GetNodeInfoAs<UQuestPlayDialogueNodeInfo>();
			if (Dialogue)
			{
				const auto Starts = UDialogue::GetDialogueStarts(Dialogue->DialogueClass);
				const bool bSpecificMissing = Dialogue->StartMode == EDialogueStartMode::Specific &&
					!Starts.ContainsByPredicate([Dialogue](const auto& Item) { return Item.StartId == Dialogue->StartId; });
				if (!Dialogue->DialogueClass || bSpecificMissing)
				{
					bComplete = false;
					if (Log) { Log->Warning(TEXT("@@: Choose a Dialogue and select a compiled Start when using Specific."), Node); }
				}
			}
			const auto* Info = Source->GetNodeInfoAs<UQuestObjectiveGroupNodeInfo>();
			if (Info)
			{
				bool bRequired = false; bool bMissing = Info->Objectives.IsEmpty();
				for (const UQuestObjective* Goal : Info->Objectives)
				{ if (!Goal) { bMissing = true; } else { bRequired |= Goal->Requirement == EQuestObjectiveRequirement::Required; } }
				if (bMissing || !bRequired)
				{
					bComplete = false;
					if (Log) { Log->Warning(TEXT("@@: Configure every Objective and include at least one Required Objective."), Node); }
				}
			}
			for (const auto* Pin : Node->Pins)
			{
				if (Pin->Direction != EGPD_Output) { continue; }
				const auto* Edge = Plan.Edges.FindByPredicate([Pin](const auto& Candidate) { return Candidate.From == Pin; });
				if (Edge) { Pending.Add(Edge->To->GetOwningNode()); }
				else if (!Dialogue || Pin->PinName != TEXT("Failed"))
				{
					bComplete = false;
					if (Log && Info) { Log->Warning(TEXT("@@: Connect both Succeeded and Failed to finish this stage's flow."), Node); }
					if (Log && Dialogue) { Log->Warning(TEXT("@@: Connect Completed to continue the Quest after playback."), Node); }
				}
			}
		}
		return bComplete;
	}
}

void FQuestCompilerContext::PreCompile()
{
	// The engine performs its first compile before CreateBlueprint returns to the factory.
	if (Blueprint->bIsNewlyCreated && !FRPGGraphEditorUtils::GetGraphByName(Blueprint, UQuestBlueprint::QuestGraphName))
	{
		if (UEdGraph* Events = FRPGGraphEditorUtils::GetGraphByName(Blueprint, UEdGraphSchema_K2::GN_EventGraph))
		{
			Events->Rename(*UQuestBlueprint::QuestEventGraphName.ToString(), nullptr, REN_DontCreateRedirectors | REN_NonTransactional);
		}
		else
		{
			// DataAsset parents do not receive an engine EventGraph; preserve the Quest Blueprint extension surface explicitly.
			UEdGraph* NewEvents = FBlueprintEditorUtils::CreateNewGraph(Blueprint, UQuestBlueprint::QuestEventGraphName,
				UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
			FBlueprintEditorUtils::AddUbergraphPage(Blueprint, NewEvents);
		}
		UEdGraph* Graph = FBlueprintEditorUtils::CreateNewGraph(Blueprint, UQuestBlueprint::QuestGraphName,
			UEdGraph::StaticClass(), UQuestGraphSchema::StaticClass());
		Graph->bAllowDeletion = false;
		Graph->bAllowRenaming = false;
		FBlueprintEditorUtils::AddUbergraphPage(Blueprint, Graph);
		Graph->GetSchema()->CreateDefaultNodesForGraph(*Graph);
	}
	FKismetCompilerContext::PreCompile();
	FRPGGraphCompilationPlan Plan; FString Diagnostic;
	if (!QuestCompiler::BuildPlan(Blueprint, Plan, Diagnostic)) { MessageLog.Error(*Diagnostic); }
	else { QuestCompiler::IsComplete(Plan, &MessageLog); }
}

void FQuestCompilerContext::FinishCompilingClass(UClass* InClass)
{
	FRPGBlueprintCompilerContext::FinishCompilingClass(InClass);
	// Class-owned data must also be built on the first compile, which has no old CDO to propagate.
	auto* Class = CastChecked<UQuestBlueprintGeneratedClass>(InClass);
	Class->QuestId = CastChecked<UQuestBlueprint>(Blueprint)->AuthoredId;
	FRPGGraphCompilationPlan Plan; FString Diagnostic;
	Class->RuntimeGraph = nullptr;
	if (!QuestCompiler::BuildPlan(Blueprint, Plan, Diagnostic)) { return; }
	auto* Graph = NewObject<UQuestGraph>(Class);
	Graph->EntryNodeGuid = Plan.Entries[0]->NodeGuid;
	Graph->bIsFlowComplete = QuestCompiler::IsComplete(Plan);
	for (const auto& Node : Plan.Nodes)
	{
		const auto* Source = CastChecked<UQuestGraphNode>(Node.Source);
		auto& Copy = Graph->Nodes.AddDefaulted_GetRef();
		Copy.NodeGuid = Source->NodeGuid;
		Copy.NodeType = Source->GetQuestNodeType();
		Copy.Notes = Source->GetNodeInfoAs<UQuestNodeInfo>()->Notes;
		if (const auto* Info = Source->GetNodeInfoAs<UQuestEndNodeInfo>()) { Copy.EndResult = Info->Result; }
		if (const auto* Info = Source->GetNodeInfoAs<UQuestObjectiveGroupNodeInfo>())
		{
			Copy.GroupName = Info->GroupName;
			for (const UQuestObjective* Goal : Info->Objectives)
			{
				Copy.Objectives.Add(Goal ? DuplicateObject<UQuestObjective>(Goal, Graph,
					MakeUniqueObjectName(Graph, Goal->GetClass(), Goal->GetFName())) : nullptr);
			}
		}
		if (const auto* Info = Source->GetNodeInfoAs<UQuestPlayDialogueNodeInfo>())
		{
			Copy.DialogueClass = Info->DialogueClass;
			Copy.DialogueStart.Mode = Info->StartMode;
			if (Info->StartMode == EDialogueStartMode::Specific) { Copy.DialogueStart.StartId = Info->StartId; }
		}
		for (const auto& Edge : Plan.Edges)
		{
			if (Edge.From->GetOwningNode() != Source) { continue; }
			auto& Transition = Copy.Transitions.AddDefaulted_GetRef();
			Transition.Output = Source->GetQuestNodeType() == EQuestNodeType::Start || Edge.From->PinName == TEXT("Completed")
				? EQuestFlowOutput::Next :
				Edge.From->PinName == TEXT("Succeeded") ? EQuestFlowOutput::Succeeded : EQuestFlowOutput::Failed;
			Transition.TargetNodeGuid = Edge.To->GetOwningNode()->NodeGuid;
			// Keep the original Start successor field readable for existing consumers and saved graphs.
			if (Copy.NodeType == EQuestNodeType::Start) { Copy.NextNodeGuid = Transition.TargetNodeGuid; }
		}
	}
	Class->RuntimeGraph = Graph;
}

bool FQuestBlueprintCompiler::CanCompile(const UBlueprint* Blueprint)
{
	return Blueprint && Blueprint->ParentClass && Blueprint->ParentClass->IsChildOf(UQuest::StaticClass());
}
void FQuestBlueprintCompiler::Compile(UBlueprint* Blueprint, const FKismetCompilerOptions& Options, FCompilerResultsLog& Log)
{
	FQuestCompilerContext Context(Blueprint, Log, Options);
	Context.Compile();
}
bool FQuestBlueprintCompiler::GetBlueprintTypesForClass(UClass* ParentClass, UClass*& BlueprintClass, UClass*& GeneratedClass) const
{
	if (!ParentClass || !ParentClass->IsChildOf(UQuest::StaticClass())) { return false; }
	BlueprintClass = UQuestBlueprint::StaticClass();
	GeneratedClass = UQuestBlueprintGeneratedClass::StaticClass();
	return true;
}
