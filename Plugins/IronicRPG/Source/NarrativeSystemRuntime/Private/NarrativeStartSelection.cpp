// Copyright Ironic Studio. All Rights Reserved.

#include "NarrativeSystemComponent.h"
#include "NarrativeRuntimeGraph.h"
#include "Narrative/Dialogue.h"
#include "Narrative/DialogueSubsystem.h"
#include "Nodes/NarrativeConditionalStartInfo.h"
#include "UObject/StrongObjectPtr.h"

UNarrativeRuntimeNode* UNarrativeSystemComponent::SelectDialogueStart(const FDialogueStartSelection& Selection, UDialogueSubsystem* Progress,
	FGuid DialogueId, bool bAllowReplay, FGuid& StartId)
{
	const auto Reject = [this](const FString& Diagnostic) -> UNarrativeRuntimeNode*
	{
		LastDiagnostic = Diagnostic;
		return nullptr;
	};
	if (Selection.Mode == EDialogueStartMode::Default) { return ActiveGraph->EntryNode; }

	TArray<UNarrativeRuntimeNode*> Candidates;
	UNarrativeRuntimeNode* Explicit = nullptr;
	TSet<int32> Priorities;
	TSet<FGuid> Ids;
	TSet<FName> Names;
	for (const auto& Node : ActiveGraph->ConditionalStarts)
	{
		const auto* Info = Node ? Cast<UNarrativeConditionalStartInfo>(Node->NodeInfo) : nullptr;
		if (!Info || Node == ActiveGraph->EntryNode || !ActiveGraph->Nodes.Contains(Node.Get()) || Node->InputPin ||
			!Info->StartId.IsValid() || Info->StartName.IsNone() || Ids.Contains(Info->StartId) || Names.Contains(Info->StartName))
		{
			return Reject(TEXT("The compiled Dialogue contains an invalid or duplicated named Start."));
		}
		Ids.Add(Info->StartId);
		Names.Add(Info->StartName);
		if (Info->StartId == Selection.StartId) { Explicit = Node.Get(); }
		if (Info->bIncludeInAuto && Selection.Mode == EDialogueStartMode::Auto)
		{
			if (Priorities.Contains(Info->Priority))
			{ return Reject(FString::Printf(TEXT("Dialogue has duplicate Auto Start priority %d."), Info->Priority)); }
			if (!Info->EnterConditions.HasConditions())
			{ return Reject(FString::Printf(TEXT("Auto Start '%s' requires an enter condition."), *Info->StartName.ToString())); }
			Priorities.Add(Info->Priority);
			Candidates.Add(Node.Get());
		}
	}
	const bool bExplicit = Selection.Mode == EDialogueStartMode::Specific;
	if (bExplicit)
	{
		if (!Explicit) { return Reject(TEXT("The specified Dialogue Start no longer exists.")); }
		Candidates.Add(Explicit);
	}
	else if (Selection.Mode == EDialogueStartMode::Auto)
	{
		Candidates.Sort([](const UNarrativeRuntimeNode& A, const UNarrativeRuntimeNode& B)
		{
			return CastChecked<UNarrativeConditionalStartInfo>(A.NodeInfo)->Priority >
				CastChecked<UNarrativeConditionalStartInfo>(B.NodeInfo)->Priority;
		});
	}
	else { return Reject(TEXT("Invalid Dialogue Start selection mode.")); }

	const uint64 ProgressRevision = Progress ? Progress->GetProgressRevision() : 0;
	const auto CanStillStart = [this, Progress, ProgressRevision]()
	{
		return IsValid(this) && !bEndingPlay && (!Progress || (IsValid(Progress) && Progress->IsReadyForDialogue() &&
			Progress->GetProgressRevision() == ProgressRevision));
	};
	for (UNarrativeRuntimeNode* Node : Candidates)
	{
		const auto* Info = CastChecked<UNarrativeConditionalStartInfo>(Node->NodeInfo);
		if (!bExplicit && !Info->AllowsReplay(bAllowReplay) && DialogueId.IsValid() && Progress &&
			!Progress->CanReserveDialogue(DialogueId, Info->StartId))
		{
			continue;
		}

		FString Diagnostic;
		bool bMatches;
		{
			// The graph is still unaccepted. Prevent a predicate from recursively beginning this component's playback.
			TGuardValue<bool> Guard(bPumping, true);
			bMatches = Info->EnterConditions.Evaluate(ActiveDialogue, GetOwner(), Diagnostic);
		}
		if (!CanStillStart()) { return Reject(TEXT("Dialogue playback context changed while checking Start conditions.")); }
		if (!Diagnostic.IsEmpty()) { return Reject(FString::Printf(TEXT("Start '%s': %s"), *Info->StartName.ToString(), *Diagnostic)); }
		if (!bMatches)
		{
			if (bExplicit) { return Reject(FString::Printf(TEXT("Start '%s' enter conditions were not met."), *Info->StartName.ToString())); }
			continue;
		}
		if (!bExplicit && !Info->AllowsReplay(bAllowReplay) && DialogueId.IsValid() && Progress &&
			!Progress->CanReserveDialogue(DialogueId, Info->StartId))
		{
			continue;
		}
		StartId = Info->StartId;
		return Node;
	}
	return ActiveGraph->EntryNode;
}
