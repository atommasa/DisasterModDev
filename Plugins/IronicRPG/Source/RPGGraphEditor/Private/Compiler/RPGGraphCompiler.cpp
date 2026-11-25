// Copyright Ironic Studio. All Rights Reserved.
#include "Compiler/RPGGraphCompiler.h"
#include "Nodes/RPGGraphNodeKnot.h"
#include "EdGraph/EdGraph.h"

bool FRPGGraphCompiler::BuildTopology(UEdGraph* Graph, const FRPGGraphCompilePolicy& Policy,
	FRPGGraphCompilationPlan& OutPlan, FString& Diagnostic)
{
	OutPlan = {};
	Diagnostic.Reset();
	FRPGGraphCompilationPlan Plan;
	auto Reject = [&Diagnostic](const TCHAR* Message) { Diagnostic = Message; return false; };
	if (!Graph || !Policy.IsExecutable || !Policy.IsEntry) { return Reject(TEXT("Graph compilation requires a graph and node policies.")); }
	TSet<UEdGraphNode*> Included;
	TSet<FGuid> NodeIds;
	for (UEdGraphNode* Source : Graph->Nodes)
	{
		if (!Source || !Policy.IsExecutable(Source)) { continue; }
		if (!Source->NodeGuid.IsValid() || NodeIds.Contains(Source->NodeGuid))
		{ return Reject(TEXT("Graph contains an invalid or duplicate executable node id.")); }
		NodeIds.Add(Source->NodeGuid);
		Included.Add(Source);
		auto& Node = Plan.Nodes.AddDefaulted_GetRef();
		Node.Source = Source;
		if (Policy.IsEntry(Source)) { Plan.Entries.Add(Source); }
		TSet<FGuid> PinIds; // A pin is identified by its owning node and pin id.
		for (UEdGraphPin* Pin : Source->Pins)
		{
			if (!Pin || Pin->GetOwningNode() != Source || !Pin->PinId.IsValid() || PinIds.Contains(Pin->PinId))
			{ return Reject(TEXT("Graph contains an invalid or duplicate pin id.")); }
			PinIds.Add(Pin->PinId);
			if (Pin->Direction == EGPD_Input) { Node.Inputs.Add(Pin); }
			else if (Pin->Direction == EGPD_Output) { Node.Outputs.Add(Pin); }
			else { return Reject(TEXT("Graph pin direction is invalid.")); }
		}
		if (!Policy.bAllowMultipleInputs && Node.Inputs.Num() > 1) { return Reject(TEXT("This graph allows at most one input per node.")); }
	}
	if (Plan.Nodes.IsEmpty() || (Policy.bRequireSingleEntry && Plan.Entries.Num() != 1))
	{ return Reject(TEXT("Graph requires executable nodes and exactly one entry.")); }
	for (const auto& Node : Plan.Nodes)
	{
		for (UEdGraphPin* Output : Node.Outputs)
		{
			TArray<UEdGraphPin*> Pending = Output->LinkedTo;
			TSet<UEdGraphNode*> VisitedKnots;
			TArray<UEdGraphPin*> Targets;
			for (int32 Cursor = 0; Cursor < Pending.Num(); ++Cursor)
			{
				UEdGraphPin* Target = Pending[Cursor];
				if (!Target || !Target->GetOwningNode() || Target->GetOwningNode()->GetGraph() != Graph)
				{ return Reject(TEXT("Graph edge points outside this graph.")); }
				if (auto* Knot = Cast<URPGGraphNodeKnot>(Target->GetOwningNode()))
				{
					if (Target != Knot->GetInputPin()) { return Reject(TEXT("Reroute edges must enter an input pin.")); }
					if (VisitedKnots.Contains(Knot)) { continue; }
					VisitedKnots.Add(Knot);
					if (UEdGraphPin* Forward = Knot->GetOutputPin()) { Pending.Append(Forward->LinkedTo); }
					continue;
				}
				if (!Included.Contains(Target->GetOwningNode()) || Target->Direction != EGPD_Input ||
					!Target->GetOwningNode()->Pins.Contains(Target))
				{ return Reject(TEXT("Graph edge does not target an exported input pin.")); }
				Targets.AddUnique(Target);
			}
			if ((!Output->LinkedTo.IsEmpty() && Targets.IsEmpty()) || (!Policy.bAllowOutputFanOut && Targets.Num() > 1))
			{ return Reject(TEXT("Connected output has no executable target or violates the graph fan-out policy.")); }
			// Preserve authored link order when possible; single-target exports are deterministic by construction.
			for (UEdGraphPin* Target : Targets) { Plan.Edges.Add({ Output, Target }); }
		}
	}
	OutPlan = MoveTemp(Plan);
	return true;
}
