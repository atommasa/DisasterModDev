// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "QuestObjective.h"
#include "Tests/QuestObjectiveTestTypes.h"
#include "UObject/StrongObjectPtr.h"
#include "Engine/World.h"
#include "Editor.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "EdGraphSchema_K2.h"
#include "K2Node_FunctionEntry.h"
#include "K2Node_Event.h"
#include "K2Node_FunctionResult.h"
#include "K2Node_CallFunction.h"
#include "K2Node_VariableSet.h"
#include <limits>

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQuestObjectiveLifecycleTest, "IronicRPG.Quest.Objective.LifecycleAndDefinitionIsolation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQuestObjectiveLifecycleTest::RunTest(const FString&)
{
	TStrongObjectPtr<UQuestObjectiveLogicTest> Definition(NewObject<UQuestObjectiveLogicTest>());
	Definition->Settings = NewObject<UQuestObjectiveTestSettings>(Definition.Get());
	TStrongObjectPtr<UObject> Owner(NewObject<UQuestObjectiveTestObserver>());
	TStrongObjectPtr<UQuestObjectiveTestObserver> Observer(NewObject<UQuestObjectiveTestObserver>());
	TStrongObjectPtr<UWorld> World(UWorld::CreateWorld(EWorldType::Game, false));
	TestFalse(TEXT("Definition cannot activate"), Definition->ActivateObjective());
	TestFalse(TEXT("Definition cannot report progress"), Definition->ReportProgress(0.5f));
	TestNull(TEXT("Invalid owner rejected"), Definition->CreateExecutionInstance(nullptr));
	TStrongObjectPtr<UQuestObjectiveLogicTest> Goal(CastChecked<UQuestObjectiveLogicTest>(Definition->CreateExecutionInstance(Owner.Get())));
	TStrongObjectPtr<UQuestObjectiveLogicTest> Other(CastChecked<UQuestObjectiveLogicTest>(Definition->CreateExecutionInstance(Owner.Get())));
	TestEqual(TEXT("Clone preserves goal identity"), Goal->ObjectiveId, Definition->ObjectiveId);
	TestTrue(TEXT("Clone deeply copies settings"), Goal->Settings != Definition->Settings && Goal->Settings != Other->Settings);
	Goal->OnProgressChanged.AddDynamic(Observer.Get(), &UQuestObjectiveTestObserver::HandleProgress);
	Goal->OnFinished.AddDynamic(Observer.Get(), &UQuestObjectiveTestObserver::HandleFinished);
	TestTrue(TEXT("Instance activates"), Goal->ActivateObjective(World.Get()));
	TestEqual(TEXT("Active context supplies world"), Goal->GetWorld(), World.Get());
	TestEqual(TEXT("Activation evaluates once"), Goal->Evaluations, 1);
	TestFalse(TEXT("Recursive evaluation rejected"), Goal->bNestedRefreshAccepted);
	TestFalse(TEXT("Repeated activation rejected"), Goal->ActivateObjective());
	TestNull(TEXT("Running instance is not a definition factory"), Goal->CreateExecutionInstance(Owner.Get()));
	TestTrue(TEXT("Progress accepted"), Goal->ReportProgress(0.4f));
	TestEqual(TEXT("Progress notification"), Observer->LastProgress, 0.4f);
	TestTrue(TEXT("Progress clamps"), Goal->ReportProgress(2.f));
	TestEqual(TEXT("Progress alone does not resolve"), Goal->GetObjectiveState(), EQuestObjectiveState::Active);
	TestTrue(TEXT("Complete accepted"), Goal->CompleteObjective());
	TestEqual(TEXT("Success recorded"), Goal->GetObjectiveState(), EQuestObjectiveState::Succeeded);
	TestEqual(TEXT("Single cleanup"), Goal->Deactivations, 1);
	TestTrue(TEXT("Context available during cleanup"), Goal->bContextAvailableDuringCleanup);
	TestNull(TEXT("Context released after cleanup"), Goal->GetContextObject());
	TestNull(TEXT("World released after cleanup"), Goal->GetWorld());
	TestFalse(TEXT("Nested cleanup completion rejected"), Goal->bNestedCompleteAccepted);
	TestFalse(TEXT("Nested notification failure rejected"), Observer->bNestedFinishAccepted);
	TestEqual(TEXT("One finished notification"), Observer->Finishes, 1);
	TestFalse(TEXT("Repeated failure rejected"), Goal->FailObjective());
	TestFalse(TEXT("Late progress rejected"), Goal->ReportProgress(0.2f));
	TestFalse(TEXT("Late refresh rejected"), Goal->RefreshObjective());
	TestFalse(TEXT("Finished instance cannot restart"), Goal->ActivateObjective());
	TestEqual(TEXT("Other instance remains inactive"), Other->GetObjectiveState(), EQuestObjectiveState::Inactive);
	TestEqual(TEXT("Definition not executed"), Definition->Activations, 0);
	TestEqual(TEXT("Definition has no live progress"), Definition->GetProgress(), 0.f);
	Other->Evaluation = EQuestObjectiveEvaluation::Failed;
	TestTrue(TEXT("Failure evaluation activates"), Other->ActivateObjective(World.Get()));
	TestEqual(TEXT("Evaluation resolves failure"), Other->GetObjectiveState(), EQuestObjectiveState::Failed);
	TestEqual(TEXT("Failure cleans once"), Other->Deactivations, 1);
	World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQuestObjectiveReentryTest, "IronicRPG.Quest.Objective.SynchronousCompletionCancellationAndReentry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQuestObjectiveReentryTest::RunTest(const FString&)
{
	TStrongObjectPtr<UQuestObjectiveLogicTest> Definition(NewObject<UQuestObjectiveLogicTest>());
	TStrongObjectPtr<UObject> Owner(NewObject<UQuestObjectiveTestObserver>());
	TStrongObjectPtr<UQuestObjectiveTestObserver> Observer(NewObject<UQuestObjectiveTestObserver>());
	Definition->bCompleteOnActivate = true;
	TStrongObjectPtr<UQuestObjectiveLogicTest> Immediate(CastChecked<UQuestObjectiveLogicTest>(Definition->CreateExecutionInstance(Owner.Get())));
	Immediate->OnFinished.AddDynamic(Observer.Get(), &UQuestObjectiveTestObserver::HandleFinished);
	TestTrue(TEXT("Synchronous completion activation accepted"), Immediate->ActivateObjective());
	TestEqual(TEXT("No evaluation after activation already completed"), Immediate->Evaluations, 0);
	TestEqual(TEXT("Synchronous completion notifies once"), Observer->Finishes, 1);
	Definition->bCompleteOnActivate = false;
	TStrongObjectPtr<UQuestObjectiveLogicTest> Cancelled(CastChecked<UQuestObjectiveLogicTest>(Definition->CreateExecutionInstance(Owner.Get())));
	TestTrue(TEXT("Pending objective starts"), Cancelled->ActivateObjective());
	TestTrue(TEXT("Cancel accepted"), Cancelled->CancelObjective());
	TestEqual(TEXT("Cancel differs from failure"), Cancelled->GetObjectiveState(), EQuestObjectiveState::Cancelled);
	TestEqual(TEXT("Cancel cleans once"), Cancelled->Deactivations, 1);
	TestFalse(TEXT("Cancelled callback cannot complete"), Cancelled->CompleteObjective());
	Observer->bCompleteOnProgress = true; Observer->bCollectOnFinish = true;
	// No external strong reference: the public callback wrappers must keep this goal alive through reentrant GC.
	auto* Goal = Definition->CreateExecutionInstance(Owner.Get());
	TWeakObjectPtr<UQuestObjective> WeakGoal(Goal);
	Goal->OnProgressChanged.AddDynamic(Observer.Get(), &UQuestObjectiveTestObserver::HandleProgress);
	Goal->OnFinished.AddDynamic(Observer.Get(), &UQuestObjectiveTestObserver::HandleFinished);
	TestTrue(TEXT("Reentrant goal starts"), Goal->ActivateObjective());
	TestTrue(TEXT("Progress callback can complete"), Goal->ReportProgress(0.25f));
	TestTrue(TEXT("Callback GC retains in-flight goal"), WeakGoal.IsValid());
	TestEqual(TEXT("Reentrant success emitted once"), Observer->Finishes, 2);
	TestEqual(TEXT("Final progress normalized"), Observer->LastProgress, 1.f);
	TestEqual(TEXT("Completed state retained"), Goal->GetObjectiveState(), EQuestObjectiveState::Succeeded);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQuestObjectiveBlueprintLogicTest, "IronicRPG.Quest.Objective.BlueprintOverridesExecute",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQuestObjectiveBlueprintLogicTest::RunTest(const FString&)
{
	const FName Name = MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), TEXT("ObjectiveLogicBP"));
	TStrongObjectPtr<UBlueprint> Blueprint(FKismetEditorUtilities::CreateBlueprint(UQuestObjective::StaticClass(), GetTransientPackage(), Name,
		BPTYPE_Normal, TEXT("QuestObjectiveLogicTest")));
	auto Override = [&Blueprint](FName Function)
	{
		auto* Graph = FBlueprintEditorUtils::CreateNewGraph(Blueprint.Get(), Function, UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
		FBlueprintEditorUtils::AddFunctionGraph<UClass>(Blueprint.Get(), Graph, false, UQuestObjective::StaticClass());
		return Graph;
	};
	auto* Evaluate = Override(TEXT("EvaluateObjective"));
	for (UEdGraphNode* Node : Evaluate->Nodes)
	{ if (auto* Result = Cast<UK2Node_FunctionResult>(Node)) { Result->FindPinChecked(TEXT("ReturnValue"))->DefaultValue = TEXT("Succeeded"); } }
	auto* Activated = Override(TEXT("OnActivated"));
	FGraphNodeCreator<UK2Node_CallFunction> CallCreator(*Activated);
	auto* Report = CallCreator.CreateNode();
	Report->FunctionReference.SetSelfMember(GET_FUNCTION_NAME_CHECKED(UQuestObjective, ReportProgress)); CallCreator.Finalize();
	Report->FindPinChecked(TEXT("NewProgress"))->DefaultValue = TEXT("0.25");
	for (UEdGraphNode* Node : Activated->Nodes)
	{
		if (auto* Entry = Cast<UK2Node_FunctionEntry>(Node))
		{ Entry->GetThenPin()->BreakAllPinLinks(); Entry->GetThenPin()->MakeLinkTo(Report->GetExecPin()); }
		if (auto* Result = Cast<UK2Node_FunctionResult>(Node)) { Report->GetThenPin()->MakeLinkTo(Result->GetExecPin()); }
	}
	FEdGraphPinType BoolType; BoolType.PinCategory = UEdGraphSchema_K2::PC_Boolean;
	FBlueprintEditorUtils::AddMemberVariable(Blueprint.Get(), TEXT("DidCleanup"), BoolType);
	auto* Deactivated = Override(TEXT("OnDeactivated"));
	FGraphNodeCreator<UK2Node_VariableSet> SetCreator(*Deactivated);
	auto* Set = SetCreator.CreateNode(); Set->VariableReference.SetSelfMember(TEXT("DidCleanup")); SetCreator.Finalize();
	Set->FindPinChecked(TEXT("DidCleanup"))->DefaultValue = TEXT("true");
	for (UEdGraphNode* Node : Deactivated->Nodes)
	{
		if (auto* Entry = Cast<UK2Node_FunctionEntry>(Node))
		{ Entry->GetThenPin()->BreakAllPinLinks(); Entry->GetThenPin()->MakeLinkTo(Set->GetExecPin()); }
		if (auto* Result = Cast<UK2Node_FunctionResult>(Node)) { Set->GetThenPin()->MakeLinkTo(Result->GetExecPin()); }
	}
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint.Get());
	FKismetEditorUtilities::CompileBlueprint(Blueprint.Get());
	if (!TestEqual(TEXT("Real Blueprint overrides compile"), Blueprint->Status, BS_UpToDate)) { return false; }
	for (FName Function : { FName(TEXT("OnActivated")), FName(TEXT("EvaluateObjective")), FName(TEXT("OnDeactivated")) })
	{
		TestEqual(TEXT("Override belongs to Blueprint"), Blueprint->GeneratedClass->FindFunctionByName(Function)->GetOuterUClass(),
			Blueprint->GeneratedClass.Get());
		TestEqual(TEXT("Only void lifecycle hooks can be placed as events"),
			UEdGraphSchema_K2::FunctionCanBePlacedAsEvent(UQuestObjective::StaticClass()->FindFunctionByName(Function)),
			Function != TEXT("EvaluateObjective"));
	}
	TStrongObjectPtr<UQuestObjective> Definition(NewObject<UQuestObjective>(GetTransientPackage(), Blueprint->GeneratedClass));
	TStrongObjectPtr<UQuestObjective> Goal(Definition->CreateExecutionInstance(GetTransientPackage()));
	TStrongObjectPtr<UQuestObjectiveTestObserver> Observer(NewObject<UQuestObjectiveTestObserver>());
	Goal->OnProgressChanged.AddDynamic(Observer.Get(), &UQuestObjectiveTestObserver::HandleProgress);
	Goal->OnFinished.AddDynamic(Observer.Get(), &UQuestObjectiveTestObserver::HandleFinished);
	FEditorScriptExecutionGuard AllowBlueprint;
	TestTrue(TEXT("Blueprint logic activates"), Goal->ActivateObjective());
	TestEqual(TEXT("Blueprint evaluation completes"), Goal->GetObjectiveState(), EQuestObjectiveState::Succeeded);
	TestEqual(TEXT("Blueprint activation reported progress and success finalized it"), Observer->ProgressEvents, 2);
	TestEqual(TEXT("Blueprint finish notified once"), Observer->Finishes, 1);
	const auto* Cleanup = FindFProperty<FBoolProperty>(Blueprint->GeneratedClass, TEXT("DidCleanup"));
	if (TestNotNull(TEXT("Blueprint cleanup variable"), Cleanup))
	{
		TestTrue(TEXT("Blueprint cleanup executed"), Cleanup->GetPropertyValue_InContainer(Goal.Get()));
		TestFalse(TEXT("Definition never executed"), Cleanup->GetPropertyValue_InContainer(Definition.Get()));
	}
	Blueprint->ClearFlags(RF_Standalone);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQuestObjectiveTickLifecycleTest, "IronicRPG.Quest.Objective.TickLifecycleWorldAndPause",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQuestObjectiveTickLifecycleTest::RunTest(const FString&)
{
	TStrongObjectPtr<UQuestObjectiveTickTest> Definition(NewObject<UQuestObjectiveTickTest>());
	TStrongObjectPtr<UQuestObjectiveTestObserver> Owner(NewObject<UQuestObjectiveTestObserver>());
	TStrongObjectPtr<UWorld> World(UWorld::CreateWorld(EWorldType::Game, false));
	TStrongObjectPtr<UWorld> OtherWorld(UWorld::CreateWorld(EWorldType::Game, false));
	TStrongObjectPtr<UQuestObjectiveTickTest> Disabled(CastChecked<UQuestObjectiveTickTest>(Definition->CreateExecutionInstance(Owner.Get())));
	Disabled->ActivateObjective(World.Get());
	FTickableGameObject::TickObjects(World.Get(), LEVELTICK_All, false, 0.5f);
	TestFalse(TEXT("Tick is opt in"), Definition->bTickEnabled);
	TestEqual(TEXT("Event-driven objective does not tick or reevaluate"), Disabled->Evaluations, 1);
	TestEqual(TEXT("No disabled OnTick"), Disabled->Ticks, 0);
	Definition->bTickEnabled = true;
	TStrongObjectPtr<UQuestObjectiveTickTest> Goal(CastChecked<UQuestObjectiveTickTest>(Definition->CreateExecutionInstance(Owner.Get())));
	TestFalse(TEXT("Definitions never tick"), Definition->IsTickable());
	TestFalse(TEXT("Inactive execution never ticks"), Goal->IsTickable());
	Goal->ActivateObjective(World.Get());
	TestTrue(TEXT("Active tick goal registered"), Goal->IsTickable());
	TestEqual(TEXT("Native tick bound to execution World"), Goal->GetTickableGameObjectWorld(), World.Get());
	FTickableGameObject::TickObjects(OtherWorld.Get(), LEVELTICK_All, false, 0.5f);
	FTickableGameObject::TickObjects(World.Get(), LEVELTICK_All, true, 0.5f);
	FTickableGameObject::TickObjects(World.Get(), LEVELTICK_TimeOnly, false, 0.5f);
	Goal->Tick(0.f); Goal->Tick(-1.f); Goal->Tick(std::numeric_limits<float>::infinity());
	TestEqual(TEXT("Wrong World, pause, time-only and invalid deltas skip OnTick"), Goal->Ticks, 0);
	FTickableGameObject::TickObjects(World.Get(), LEVELTICK_All, false, 0.25f);
	TestEqual(TEXT("Exactly one callback, no recursive tick"), Goal->Ticks, 1);
	TestEqual(TEXT("Continuous measurement receives game delta"), Goal->Distance, 25.f);
	TestEqual(TEXT("Tick automatically reevaluates"), Goal->Evaluations, 2);
	TestEqual(TEXT("Progress reported"), Goal->GetProgress(), 0.25f);
	FTickableGameObject::TickObjects(World.Get(), LEVELTICK_All, false, 0.75f);
	TestEqual(TEXT("Automatic evaluation completes after measurement"), Goal->GetObjectiveState(), EQuestObjectiveState::Succeeded);
	TestFalse(TEXT("Completion unregisters tick"), Goal->IsTickable());
	FTickableGameObject::TickObjects(World.Get(), LEVELTICK_All, false, 1.f);
	TestEqual(TEXT("No callback after completion"), Goal->Ticks, 2);
	TStrongObjectPtr<UQuestObjectiveTickTest> Cancelled(CastChecked<UQuestObjectiveTickTest>(Definition->CreateExecutionInstance(Owner.Get())));
	Cancelled->ActivateObjective(World.Get()); Cancelled->CancelObjective();
	FTickableGameObject::TickObjects(World.Get(), LEVELTICK_All, false, 0.5f);
	TestEqual(TEXT("Cancelled goal never ticks"), Cancelled->Ticks, 0);
	TestEqual(TEXT("Definition measurement unchanged"), Definition->Distance, 0.f);
	Disabled->CancelObjective();
	OtherWorld->DestroyWorld(false); World->DestroyWorld(false);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQuestObjectiveBlueprintTickTest, "IronicRPG.Quest.Objective.BlueprintTickOverrideExecutes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQuestObjectiveBlueprintTickTest::RunTest(const FString&)
{
	TStrongObjectPtr<UBlueprint> Blueprint(FKismetEditorUtilities::CreateBlueprint(UQuestObjective::StaticClass(), GetTransientPackage(),
		MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), TEXT("ObjectiveTickBP")), BPTYPE_Normal, TEXT("QuestTickTest")));
	FEdGraphPinType FloatType; FloatType.PinCategory = UEdGraphSchema_K2::PC_Real; FloatType.PinSubCategory = UEdGraphSchema_K2::PC_Float;
	FBlueprintEditorUtils::AddMemberVariable(Blueprint.Get(), TEXT("LastTickDelta"), FloatType);
	auto* Graph = FBlueprintEditorUtils::CreateNewGraph(Blueprint.Get(), TEXT("OnTick"), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
	FBlueprintEditorUtils::AddFunctionGraph<UClass>(Blueprint.Get(), Graph, false, UQuestObjective::StaticClass());
	FGraphNodeCreator<UK2Node_VariableSet> SetCreator(*Graph);
	auto* Set = SetCreator.CreateNode(); Set->VariableReference.SetSelfMember(TEXT("LastTickDelta")); SetCreator.Finalize();
	FGraphNodeCreator<UK2Node_CallFunction> CompleteCreator(*Graph);
	auto* Complete = CompleteCreator.CreateNode();
	Complete->FunctionReference.SetSelfMember(GET_FUNCTION_NAME_CHECKED(UQuestObjective, CompleteObjective)); CompleteCreator.Finalize();
	for (UEdGraphNode* Node : Graph->Nodes)
	{
		if (auto* Entry = Cast<UK2Node_FunctionEntry>(Node))
		{
			Entry->GetThenPin()->BreakAllPinLinks(); Entry->GetThenPin()->MakeLinkTo(Set->GetExecPin());
			Entry->FindPinChecked(TEXT("DeltaSeconds"))->MakeLinkTo(Set->FindPinChecked(TEXT("LastTickDelta")));
		}
		if (auto* Result = Cast<UK2Node_FunctionResult>(Node)) { Complete->GetThenPin()->MakeLinkTo(Result->GetExecPin()); }
	}
	Set->GetThenPin()->MakeLinkTo(Complete->GetExecPin());
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint.Get());
	FKismetEditorUtilities::CompileBlueprint(Blueprint.Get());
	if (!TestEqual(TEXT("Real OnTick override compiles"), Blueprint->Status, BS_UpToDate)) { return false; }
	TStrongObjectPtr<UWorld> World(UWorld::CreateWorld(EWorldType::Game, false));
	TStrongObjectPtr<UQuestObjective> Definition(NewObject<UQuestObjective>(GetTransientPackage(), Blueprint->GeneratedClass));
	Definition->bTickEnabled = true;
	TStrongObjectPtr<UQuestObjective> Goal(Definition->CreateExecutionInstance(GetTransientPackage()));
	FEditorScriptExecutionGuard AllowBlueprint;
	Goal->ActivateObjective(World.Get());
	FTickableGameObject::TickObjects(World.Get(), LEVELTICK_All, false, 0.25f);
	TestEqual(TEXT("Blueprint OnTick completes goal"), Goal->GetObjectiveState(), EQuestObjectiveState::Succeeded);
	const auto* Delta = FindFProperty<FFloatProperty>(Blueprint->GeneratedClass, TEXT("LastTickDelta"));
	if (TestNotNull(TEXT("Blueprint delta variable"), Delta))
	{
		TestEqual(TEXT("Delta parameter forwarded"), Delta->GetPropertyValue_InContainer(Goal.Get()), 0.25f);
		TestEqual(TEXT("Definition not ticked"), Delta->GetPropertyValue_InContainer(Definition.Get()), 0.f);
	}
	TestFalse(TEXT("Blueprint completion unregisters tick"), Goal->IsTickable());
	World->DestroyWorld(false);
	Blueprint->ClearFlags(RF_Standalone);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQuestObjectiveEventGraphTest, "IronicRPG.Quest.Objective.EventGraphLifecycleOverrides",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQuestObjectiveEventGraphTest::RunTest(const FString&)
{
	const FName Name = MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), TEXT("ObjectiveEventsBP"));
	TStrongObjectPtr<UBlueprint> Blueprint(FKismetEditorUtilities::CreateBlueprint(UQuestObjective::StaticClass(), GetTransientPackage(), Name,
		BPTYPE_Normal, TEXT("QuestObjectiveEventTest")));
	auto* Graph = FBlueprintEditorUtils::CreateNewGraph(Blueprint.Get(), UEdGraphSchema_K2::GN_EventGraph,
		UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
	FBlueprintEditorUtils::AddUbergraphPage(Blueprint.Get(), Graph);
	auto Event = [Graph](FName Function)
	{
		FGraphNodeCreator<UK2Node_Event> Creator(*Graph);
		auto* Node = Creator.CreateNode(); Node->EventReference.SetExternalMember(Function, UQuestObjective::StaticClass());
		Node->bOverrideFunction = true; Creator.Finalize(); return Node;
	};
	auto* Activated = Event(TEXT("OnActivated"));
	FGraphNodeCreator<UK2Node_CallFunction> ReportCreator(*Graph);
	auto* Report = ReportCreator.CreateNode();
	Report->FunctionReference.SetSelfMember(GET_FUNCTION_NAME_CHECKED(UQuestObjective, ReportProgress)); ReportCreator.Finalize();
	Report->FindPinChecked(TEXT("NewProgress"))->DefaultValue = TEXT("0.25");
	Activated->FindPinChecked(UEdGraphSchema_K2::PN_Then)->MakeLinkTo(Report->GetExecPin());
	FEdGraphPinType ResultType; ResultType.PinCategory = UEdGraphSchema_K2::PC_Byte;
	ResultType.PinSubCategoryObject = StaticEnum<EQuestObjectiveState>();
	FBlueprintEditorUtils::AddMemberVariable(Blueprint.Get(), TEXT("CleanupResult"), ResultType);
	auto* Deactivated = Event(TEXT("OnDeactivated"));
	FGraphNodeCreator<UK2Node_VariableSet> SetCreator(*Graph);
	auto* Set = SetCreator.CreateNode(); Set->VariableReference.SetSelfMember(TEXT("CleanupResult")); SetCreator.Finalize();
	Deactivated->FindPinChecked(UEdGraphSchema_K2::PN_Then)->MakeLinkTo(Set->GetExecPin());
	Deactivated->FindPinChecked(TEXT("Result"))->MakeLinkTo(Set->FindPinChecked(TEXT("CleanupResult")));
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint.Get());
	FKismetEditorUtilities::CompileBlueprint(Blueprint.Get());
	if (!TestEqual(TEXT("Event Graph overrides compile"), Blueprint->Status, BS_UpToDate)) { return false; }
	FEditorScriptExecutionGuard AllowBlueprint;
	TStrongObjectPtr<UQuestObjective> Definition(NewObject<UQuestObjective>(GetTransientPackage(), Blueprint->GeneratedClass));
	for (const bool bCancel : { true, false })
	{
		TStrongObjectPtr<UQuestObjective> Goal(Definition->CreateExecutionInstance(GetTransientPackage()));
		Goal->ActivateObjective();
		TestEqual(TEXT("Activation Event Graph executed"), Goal->GetProgress(), 0.25f);
		if (bCancel) { Goal->CancelObjective(); } else { Goal->CompleteObjective(); }
		const FProperty* Property = FindFProperty<FProperty>(Blueprint->GeneratedClass, TEXT("CleanupResult"));
		const FNumericProperty* Number = CastField<FNumericProperty>(Property);
		if (const auto* Enum = CastField<FEnumProperty>(Property)) { Number = Enum->GetUnderlyingProperty(); }
		if (TestNotNull(TEXT("Event Graph cleanup result"), Number))
		{
			const int64 Actual = Number->GetSignedIntPropertyValue(Property->ContainerPtrToValuePtr<void>(Goal.Get()));
			TestEqual(TEXT("Deactivation Event Graph receives the terminal result"), Actual,
				int64(bCancel ? EQuestObjectiveState::Cancelled : EQuestObjectiveState::Succeeded));
		}
	}
	Blueprint->ClearFlags(RF_Standalone);
	return true;
}

#endif
