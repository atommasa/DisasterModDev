// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "StateTree/StateTreeActionIntervalTask.h"
#include "Subsystems/ActionIntervalSubsystem.h"
#include "Tests/StateTreeConfigTestTypes.h"
#include "AIController.h"
#include "Components/StateTreeAIComponentSchema.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "NativeGameplayTags.h"
#include "StateTree.h"
#include "StateTreeCompiler.h"
#include "StateTreeCompilerLog.h"
#include "StateTreeEditorData.h"
#include "StateTreeExecutionContext.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

namespace StateTreeActionIntervalTests
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Channel, "Test.StateTree.ActionInterval");
	struct FWorld
	{
		UWorld* World;
		AAIController* Controller;
		APawn* Pawn;
		FWorld()
		{
			const auto Values = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(false)
				.CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).CreateFXSystem(false);
			World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
			GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
			Controller = World->SpawnActor<AAIController>();
			Pawn = World->SpawnActor<APawn>();
			Controller->Possess(Pawn);
		}
		~FWorld() { World->DestroyWorld(false); GEngine->DestroyWorldContext(World); }
	};
	void BindActor(UStateTreeEditorData& Editor, FGuid Node)
	{
		for (const FStateTreeExternalDataDesc& Desc : Editor.Schema->GetContextDataDescs())
		{
			if (Desc.Name == TEXT("Actor")) { Editor.AddPropertyBinding(FPropertyBindingPath(Desc.ID), FPropertyBindingPath(Node, TEXT("Actor"))); }
		}
	}
	UStateTree* MakeTaskTree(FAutomationTestBase& Test, FName Name)
	{
		UStateTree* Tree = NewObject<UStateTree>(GetTransientPackage(), Name);
		auto* Editor = NewObject<UStateTreeEditorData>(Tree);
		Tree->EditorData = Editor;
		Editor->Schema = NewObject<UStateTreeAIComponentSchema>(Editor);
		UStateTreeState& Root = Editor->AddSubTree(Name);
		auto& Task = Root.AddTask<FStateTreeStartActionIntervalTask>();
		Task.GetInstanceData().IntervalTag = Channel;
		Task.GetInstanceData().MinInterval = 1;
		Task.GetInstanceData().MaxInterval = 1;
		BindActor(*Editor, Task.ID);
		Root.AddTransition(EStateTreeTransitionTrigger::OnStateSucceeded, EStateTreeTransitionType::Succeeded);
		Root.AddTransition(EStateTreeTransitionTrigger::OnStateFailed, EStateTreeTransitionType::Failed);
		FStateTreeCompilerLog Log;
		FStateTreeCompiler Compiler(Log);
		return Test.TestTrue(TEXT("The production interval task compiles"), Compiler.Compile(*Tree)) ? Tree : nullptr;
	}
	EStateTreeRunStatus RunTask(FWorld& Fixture, UStateTree& Tree)
	{
		FStateTreeInstanceData Instance;
		FStateTreeExecutionContext Context(*Fixture.Controller, Tree, Instance);
		Context.SetContextDataByName(TEXT("AIController"), FStateTreeDataView(Fixture.Controller));
		Context.SetContextDataByName(TEXT("Actor"), FStateTreeDataView(Fixture.Pawn));
		const EStateTreeRunStatus Start = Context.Start();
		const EStateTreeRunStatus Result = Start == EStateTreeRunStatus::Running ? Context.Tick(0.0f) : Start;
		Context.Stop();
		return Result;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStateTreeActionIntervalPersistence, "IronicRPG.RPGAI.StateTree.ActionInterval.Persistence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStateTreeActionIntervalPersistence::RunTest(const FString& Parameters)
{
	using namespace StateTreeActionIntervalTests;
	FWorld Fixture;
	TStrongObjectPtr<UStateTree> First(MakeTaskTree(*this, TEXT("FirstAction")));
	TStrongObjectPtr<UStateTree> Second(MakeTaskTree(*this, TEXT("DifferentAction")));
	if (!First.IsValid() || !Second.IsValid()) { return false; }
	auto* Intervals = Fixture.World->GetSubsystem<UActionIntervalSubsystem>();
	TestEqual(TEXT("The first task finishes immediately without waiting"), RunTask(Fixture, *First), EStateTreeRunStatus::Succeeded);
	TestFalse(TEXT("Leaving and destroying the tree instance retains the deadline"), Intervals->IsIntervalReady(Fixture.Pawn, Channel));
	TestEqual(TEXT("A different tree cannot bypass the same actor channel"), RunTask(Fixture, *Second), EStateTreeRunStatus::Failed);
	TestEqual(TEXT("Failed entry and cleanup did not restart or erase the deadline"), Intervals->GetIntervalRemainingTime(Fixture.Pawn, Channel), 1.0f);
	APawn* Original = Fixture.Pawn;
	Fixture.Controller->UnPossess();
	Fixture.Pawn = Fixture.World->SpawnActor<APawn>();
	Fixture.Controller->Possess(Fixture.Pawn);
	TestEqual(TEXT("A newly controlled pawn has independent timing"), RunTask(Fixture, *Second), EStateTreeRunStatus::Succeeded);
	Fixture.Controller->UnPossess();
	Fixture.Pawn = Original;
	Fixture.Controller->Possess(Original);
	TestEqual(TEXT("Returning to the original pawn retains its previous timing"), RunTask(Fixture, *First), EStateTreeRunStatus::Failed);
	for (int32 Index = 0; Index < 12; ++Index) { Fixture.World->Tick(LEVELTICK_TimeOnly, 0.1f); }
	TestEqual(TEXT("After expiry the task can immediately permit another attempt"), RunTask(Fixture, *Second), EStateTreeRunStatus::Succeeded);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStateTreeActionIntervalPreview, "IronicRPG.RPGAI.StateTree.ActionInterval.Preview",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStateTreeActionIntervalPreview::RunTest(const FString& Parameters)
{
	using namespace StateTreeActionIntervalTests;
	FWorld Fixture;
	auto* Intervals = Fixture.World->GetSubsystem<UActionIntervalSubsystem>();
	const auto Check = [&](bool bExpectedReady, FGameplayTag Tag)
	{
		TStrongObjectPtr<UStateTree> Tree(NewObject<UStateTree>());
		auto* Editor = NewObject<UStateTreeEditorData>(Tree.Get());
		Tree->EditorData = Editor;
		Editor->Schema = NewObject<UStateTreeAIComponentSchema>(Editor);
		UStateTreeState& Root = Editor->AddSubTree(TEXT("Root"));
		auto& Probe = Root.AddTask<FStateTreeConfigProbeTask>();
		auto* BagProperty = FindFProperty<FStructProperty>(UStateTreeEditorData::StaticClass(), TEXT("RootParameterPropertyBag"));
		BagProperty->ContainerPtrToValuePtr<FInstancedPropertyBag>(Editor)->AddProperty(TEXT("Value"), EPropertyBagPropertyType::Float);
		Editor->AddPropertyBinding(FPropertyBindingPath(Editor->GetRootParametersGuid(), TEXT("Value")), FPropertyBindingPath(Probe.ID, TEXT("Value")));
		UStateTreeState& Matching = Root.AddChildState(TEXT("Matching"));
		auto& Condition = Matching.AddEnterCondition<FStateTreeActionIntervalCondition>();
		Condition.GetInstanceData().IntervalTag = Tag;
		Condition.GetInstanceData().bExpectedReady = bExpectedReady;
		BindActor(*Editor, Condition.ID);
		Root.AddChildState(TEXT("Fallback"));
		FStateTreeCompilerLog Log;
		FStateTreeCompiler Compiler(Log);
		if (!TestTrue(TEXT("The production readiness condition compiles"), Compiler.Compile(*Tree)))
		{
			Log.DumpToLog(LogTemp);
			return false;
		}
		FStateTreeInstanceData Instance;
		FStateTreeExecutionContext Context(*Fixture.Controller, *Tree, Instance);
		Context.SetContextDataByName(TEXT("AIController"), FStateTreeDataView(Fixture.Controller));
		Context.SetContextDataByName(TEXT("Actor"), FStateTreeDataView(Fixture.Pawn));
		Context.Start();
		const bool bMatches = Context.GetActiveStateNames().Contains(TEXT("Matching"));
		Context.Stop();
		return bMatches;
	};
	TestTrue(TEXT("An unused channel satisfies the ready condition"), Check(true, Channel));
	TestTrue(TEXT("Repeated previews do not consume the channel"), Check(true, Channel));
	Intervals->TryStartInterval(Fixture.Pawn, Channel, 2, 2);
	TestFalse(TEXT("An active interval rejects the ready condition"), Check(true, Channel));
	TestTrue(TEXT("The inverse check can explicitly select a waiting behavior"), Check(false, Channel));
	TestEqual(TEXT("Neither preview extends the deadline"), Intervals->GetIntervalRemainingTime(Fixture.Pawn, Channel), 2.0f);
	TestFalse(TEXT("An empty tag fails even when checking not-ready"), Check(false, FGameplayTag()));
	return true;
}
#endif
