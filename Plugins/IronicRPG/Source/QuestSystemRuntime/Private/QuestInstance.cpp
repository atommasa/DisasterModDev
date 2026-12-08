// Copyright Ironic Studio. All Rights Reserved.
#include "QuestInstance.h"
#include "QuestSubsystem.h"
#include "Quest.h"
#include "QuestGraphValidation.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "UObject/StrongObjectPtr.h"

UWorld* UQuestInstance::GetWorld() const { return Status == EQuestStatus::Active ? ExecutionWorld.Get() : nullptr; }
bool UQuestInstance::CancelQuest() { return Manager.IsValid() && Manager->CancelQuestInstance(this); }

TArray<UQuestObjective*> UQuestInstance::GetCurrentObjectives() const
{
	TArray<UQuestObjective*> Result;
	for (UQuestObjective* Goal : CurrentObjectives) { Result.Add(Goal); }
	return Result;
}

bool UQuestInstance::Prepare(UQuestSubsystem* Owner, TSubclassOf<UQuest> Class, UObject* InContext)
{
	Manager = Owner;
	QuestClass = Class;
	if (!Class || Class->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists))
	{ LastDiagnostic = TEXT("Choose a valid concrete Quest class."); return false; }
	if (!IsValid(InContext) || InContext->IsTemplate()) { LastDiagnostic = TEXT("Quest requires a live execution context."); return false; }
	UWorld* World = InContext->GetWorld();
	if (!World || !World->IsGameWorld() || World->bIsTearingDown || World->IsBeingCleanedUp() || World->GetGameInstance() != Owner->GetGameInstance())
	{ LastDiagnostic = TEXT("Quest context must belong to this GameInstance's active game world."); return false; }
	const auto* Definition = Class->GetDefaultObject<UQuest>();
	CompletionRewards = Definition->CompletionRewards;
	RetireEncountersOnSuccess = Definition->RetireEncountersOnSuccess;
	QuestId = Definition->GetId();
	if (!UQuestSubsystem::IsValidQuestId(QuestId))
	{ LastDiagnostic = TEXT("Quest Id must use q followed by exactly four digits."); return false; }
	const auto* Source = Definition->GetRuntimeGraph();
	if (!QuestRuntime::ValidateGraph(Source, NodeIndices, LastDiagnostic)) { return false; }
	if (!Definition->BlockAcceptanceWhenCleared.IsEmpty())
	{
		const auto* Encounters = IEnemyEncounterProvider::Find(World);
		for (const FEnemyEncounterKey& Key : Definition->BlockAcceptanceWhenCleared)
		{
			if (!Key.IsValid() || !Encounters)
			{
				LastDiagnostic = TEXT("The Enemy Encounter acceptance rule needs a valid key and an available save provider.");
				return false;
			}
			if (Encounters->IsEnemyEncounterCleared(*World, Key))
			{
				LastDiagnostic = TEXT("This Quest's Enemy Encounter has already been cleared.");
				return false;
			}
		}
	}
	if (RetireEncountersOnSuccess.ContainsByPredicate([](const FEnemyEncounterKey& Key) { return !Key.IsValid(); }))
	{
		LastDiagnostic = TEXT("Each Enemy Encounter retired on success needs a Zone Id and an Encounter Id.");
		return false;
	}
	if (!Definition->Prerequisites.Evaluate(const_cast<UQuest*>(Definition), InContext, LastDiagnostic))
	{
		if (LastDiagnostic.IsEmpty()) { LastDiagnostic = TEXT("Quest prerequisites are not met."); }
		return false;
	}
	if (!IsValid(InContext) || InContext->GetWorld() != World || World->bIsTearingDown || World->IsBeingCleanedUp())
	{ LastDiagnostic = TEXT("Quest context ended while evaluating prerequisites."); return false; }
	Graph = DuplicateObject<UQuestGraph>(Source, this);
	if (!QuestRuntime::ValidateGraph(Graph, NodeIndices, LastDiagnostic)) { return false; }
	Context = InContext; ExecutionWorld = World;
	InstanceId = FGuid::NewGuid();
	DisplayName = Definition->GetDisplayName().IsEmpty() ? FText::FromName(Class->GetFName()) : Definition->GetDisplayName();
	Description = Definition->GetDescription();
	Category = Definition->QuestCategory.Tag;
	Status = EQuestStatus::Active;
	PendingNodeId = Graph->EntryNodeGuid;
	return true;
}

bool UQuestInstance::IsContextValid() const
{
	const auto* Object = Context.Get();
	const auto* World = ExecutionWorld.Get();
	return Manager.IsValid() && Object && World && Object->GetWorld() == World && !World->bIsTearingDown && !World->IsBeingCleanedUp() &&
		World->GetGameInstance() == Manager->GetGameInstance();
}

void UQuestInstance::Start() { if (!bStarted) { bStarted = true; Pump(); } }

bool UQuestInstance::RequestFinish(EQuestStatus Result, EQuestEndReason Reason, const FString& Diagnostic)
{
	if (Status != EQuestStatus::Active || bFinishRequested) { return false; }
	bFinishRequested = true; RequestedStatus = Result; RequestedReason = Reason;
	if (!Diagnostic.IsEmpty()) { LastDiagnostic = Diagnostic; }
	Pump();
	return true;
}

const FQuestCompiledNode* UQuestInstance::FindNode(FGuid NodeId) const
{
	const int32* Index = NodeIndices.Find(NodeId);
	return Graph && Index && Graph->Nodes.IsValidIndex(*Index) ? &Graph->Nodes[*Index] : nullptr;
}

FGuid UQuestInstance::FindTarget(const FQuestCompiledNode& Node, EQuestFlowOutput Output) const
{
	for (const auto& Route : Node.Transitions) { if (Route.Output == Output) { return Route.TargetNodeGuid; } }
	return Output == EQuestFlowOutput::Next ? Node.NextNodeGuid : FGuid();
}

void UQuestInstance::Pump()
{
	if (!bStarted || bPumping || Status != EQuestStatus::Active) { return; }
	TStrongObjectPtr<UQuestInstance> KeepAlive(this);
	TGuardValue<bool> Guard(bPumping, true);
	int32 GoalCount = 0;
	for (const auto& Node : Graph->Nodes) { GoalCount += Node.Objectives.Num(); }
	int32 Budget = FMath::Max(1024, Graph->Nodes.Num() * 32 + GoalCount * 32);
	while (Status == EQuestStatus::Active)
	{
		if (--Budget < 0 && !bFinishRequested)
		{ RequestFinish(EQuestStatus::Failed, EQuestEndReason::RuntimeError, TEXT("Quest exceeded its synchronous update budget.")); }
		if (bFinishRequested) { Finalize(RequestedStatus, RequestedReason); break; }
		if (!IsContextValid()) { RequestFinish(EQuestStatus::Cancelled, EQuestEndReason::ContextLost); continue; }
		if (NotificationIndex < PendingViews.Num())
		{ const auto View = PendingViews[NotificationIndex++]; DispatchObjective(View); continue; }
		PendingViews.Reset(); NotificationIndex = 0;
		if (PendingNodeId.IsValid())
		{ const FGuid Next = PendingNodeId; PendingNodeId.Invalidate(); EnterNode(Next); continue; }
		if (bEvaluateGroup) { bEvaluateGroup = false; EvaluateGroup(); continue; }
		break;
	}
}

void UQuestInstance::EnterNode(FGuid NodeId)
{
	const auto* Node = FindNode(NodeId);
	if (!Node || VisitedNodes.Contains(NodeId))
	{ RequestFinish(EQuestStatus::Failed, EQuestEndReason::RuntimeError, TEXT("Quest reached an invalid or repeated node.")); return; }
	VisitedNodes.Add(NodeId); CurrentNodeId = NodeId;
	if (Node->NodeType == EQuestNodeType::Start) { PendingNodeId = FindTarget(*Node, EQuestFlowOutput::Next); return; }
	if (Node->NodeType == EQuestNodeType::End)
	{
		RequestFinish(Node->EndResult == EQuestResult::Succeeded ? EQuestStatus::Succeeded : EQuestStatus::Failed, EQuestEndReason::EndNode);
		return;
	}
	if (Node->NodeType == EQuestNodeType::PlayDialogue)
	{
		EnterPlayDialogue(*Node);
		return;
	}
	CurrentGroupId = NodeId;
	CurrentGroupName = Node->GroupName.IsEmpty() ? NSLOCTEXT("Quest", "Objectives", "Objectives") : Node->GroupName;
	// Create and subscribe every goal before any custom activation can synchronously resolve a sibling.
	for (const UQuestObjective* Definition : Node->Objectives)
	{
		auto* Goal = Definition->CreateExecutionInstance(this);
		if (!Goal)
		{ RequestFinish(EQuestStatus::Failed, EQuestEndReason::RuntimeError, TEXT("Quest could not instantiate an Objective.")); return; }
		CurrentObjectives.Add(Goal);
		auto& View = ObjectiveViews.AddDefaulted_GetRef();
		View.GroupNodeId = NodeId; View.ObjectiveId = Goal->ObjectiveId; View.DisplayName = Goal->GetDisplayLabel();
		View.Description = Goal->Description; View.Requirement = Definition->Requirement;
		ViewIndices.Add(Goal, ObjectiveViews.Num() - 1);
		Goal->OnProgressChanged.AddDynamic(this, &UQuestInstance::HandleObjectiveProgress);
		Goal->OnFinished.AddDynamic(this, &UQuestInstance::HandleObjectiveFinished);
	}
	OnGroupChanged.Broadcast(this, NodeId);
	if (UQuestSubsystem* Service = Manager.Get())
	{
		Service->OnQuestGroupChanged.Broadcast(this, NodeId);
		Service->QuestJournalChanged.Broadcast();
	}
	for (UQuestObjective* Goal : CurrentObjectives)
	{
		if (bFinishRequested) { break; }
		if (Goal->GetObjectiveState() == EQuestObjectiveState::Inactive && !Goal->ActivateObjective(Context.Get()))
		{ RequestFinish(EQuestStatus::Failed, EQuestEndReason::RuntimeError, TEXT("Quest could not activate an Objective.")); break; }
		UpdateObjective(Goal);
	}
	bEvaluateGroup = true;
}

void UQuestInstance::UpdateObjective(UQuestObjective* Objective)
{
	const int32* Index = ViewIndices.Find(Objective);
	if (!Index) { return; }
	auto& View = ObjectiveViews[*Index];
	const auto State = Objective->GetObjectiveState();
	const float Progress = Objective->GetProgress();
	if (View.State != State || View.Progress != Progress)
	{ View.State = State; View.Progress = Progress; PendingViews.Add(View); }
	bEvaluateGroup = true;
}

void UQuestInstance::DispatchObjective(const FQuestObjectiveView& View)
{
	OnObjectiveChanged.Broadcast(this, View);
	if (UQuestSubsystem* Service = Manager.Get())
	{
		Service->OnQuestObjectiveChanged.Broadcast(this, View);
		if (Status == EQuestStatus::Active) { Service->QuestJournalChanged.Broadcast(); }
	}
}

void UQuestInstance::HandleObjectiveProgress(UQuestObjective* Objective, float)
{
	if (Status != EQuestStatus::Active || bClosingGroup || !ViewIndices.Contains(Objective)) { return; }
	UpdateObjective(Objective); Pump();
}

void UQuestInstance::HandleObjectiveFinished(UQuestObjective* Objective, EQuestObjectiveState)
{
	if (Status != EQuestStatus::Active || bClosingGroup || !ViewIndices.Contains(Objective)) { return; }
	UpdateObjective(Objective); Pump();
}

void UQuestInstance::EvaluateGroup()
{
	if (!CurrentGroupId.IsValid()) { return; }
	bool bSucceeded = true; bool bFailed = false; bool bCancelled = false;
	for (UQuestObjective* Goal : CurrentObjectives)
	{
		const auto& View = ObjectiveViews[ViewIndices.FindChecked(Goal)];
		if (View.Requirement != EQuestObjectiveRequirement::Required) { continue; }
		const auto State = Goal->GetObjectiveState();
		bSucceeded &= State == EQuestObjectiveState::Succeeded;
		bFailed |= State == EQuestObjectiveState::Failed;
		bCancelled |= State == EQuestObjectiveState::Cancelled;
	}
	if (bCancelled) { RequestFinish(EQuestStatus::Cancelled, EQuestEndReason::ObjectiveCancelled); return; }
	if (!bFailed && !bSucceeded) { return; }
	const auto* Node = FindNode(CurrentGroupId);
	const FGuid Target = FindTarget(*Node, bFailed ? EQuestFlowOutput::Failed : EQuestFlowOutput::Succeeded);
	CloseGroup();
	PendingNodeId = Target;
}

void UQuestInstance::CloseGroup()
{
	TGuardValue<bool> Closing(bClosingGroup, true);
	// Fence all siblings before cleanup code can try to complete another still-active Objective.
	for (UQuestObjective* Goal : CurrentObjectives)
	{
		Goal->bAcceptingReports = false;
		Goal->OnProgressChanged.RemoveDynamic(this, &UQuestInstance::HandleObjectiveProgress);
		Goal->OnFinished.RemoveDynamic(this, &UQuestInstance::HandleObjectiveFinished);
	}
	for (UQuestObjective* Goal : CurrentObjectives)
	{
		if (Goal->GetObjectiveState() == EQuestObjectiveState::Active) { Goal->CancelObjective(); }
		UpdateObjective(Goal);
	}
	ViewIndices.Reset(); CurrentObjectives.Reset();
	CurrentGroupId.Invalidate(); CurrentGroupName = FText::GetEmpty(); bEvaluateGroup = false;
}

void UQuestInstance::Finalize(EQuestStatus Result, EQuestEndReason Reason)
{
	Status = Result; EndReason = Reason; bFinishRequested = false;
	PendingViews.Reset(); NotificationIndex = 0;
	ReleaseDialogueWait(true);
	CloseGroup(); Context.Reset();
	DialogueSourceTrigger.Reset(); DialogueSourceClass = nullptr;
	while (NotificationIndex < PendingViews.Num())
	{ const auto View = PendingViews[NotificationIndex++]; DispatchObjective(View); }
	PendingViews.Reset();
	TStrongObjectPtr<UQuestSubsystem> Service(Manager.Get());
	if (Service.IsValid()) { Service->CommitFinished(this); }
	ExecutionWorld.Reset();
	OnFinished.Broadcast(this, Status, EndReason);
	if (Service.IsValid()) { Service->OnQuestEnded.Broadcast(this, Status, EndReason); }
	OnGroupChanged.Clear(); OnObjectiveChanged.Clear(); OnFinished.Clear();
}
