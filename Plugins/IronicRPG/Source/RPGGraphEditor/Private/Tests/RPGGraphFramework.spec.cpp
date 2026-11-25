// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS
#include "Tests/RPGGraphTestTypes.h"
#include "Assets/RPGGraphAssetEditor.h"
#include "Compiler/RPGBlueprintCompiler.h"
#include "Compiler/RPGGraphCompiler.h"
#include "RPGGraphEditorUtils.h"
#include "Nodes/RPGGraphNodeKnot.h"
#include "Misc/AutomationTest.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "K2Node_CustomEvent.h"
#include "GraphEditor.h"
#include "EdGraphUtilities.h"
#include "EdGraphSchema_K2.h"
#include "SKismetInspector.h"
#include "IDetailsView.h"
#include "ScopedTransaction.h"
#include "Editor.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "HAL/PlatformApplicationMisc.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"
#include "Widgets/Text/STextBlock.h"

namespace RPGGraphFrameworkTests
{
	FRPGGraphCompilePolicy Policy()
	{
		FRPGGraphCompilePolicy Result;
		Result.IsExecutable = [](const UEdGraphNode* Node) { return Node->IsA<URPGGraphFixtureNode>(); };
		Result.IsEntry = [](const UEdGraphNode* Node) { return Node->IsA<URPGGraphFixtureEntry>(); };
		return Result;
	}

	class FCompiler : public FRPGBlueprintCompilerContext
	{
	public:
		FCompiler(UBlueprint* BP, FCompilerResultsLog& Log, const FKismetCompilerOptions& Options)
			: FRPGBlueprintCompilerContext(BP, URPGGraphFixtureGeneratedClass::StaticClass(), Log, Options) {}
		virtual void CopyTermDefaultsToDefaultObject(UObject* CDO) override
		{
			FRPGBlueprintCompilerContext::CopyTermDefaultsToDefaultObject(CDO);
			auto* Class = CastChecked<URPGGraphFixtureGeneratedClass>(NewClass);
			auto* Graph = FRPGGraphEditorUtils::GetGraphByName(Blueprint, TEXT("FixtureFlow"));
			if (!Graph) { return; }
			FRPGGraphCompilationPlan Plan;
			FString Diagnostic;
			if (!FRPGGraphCompiler::BuildTopology(Graph, Policy(), Plan, Diagnostic)) { MessageLog.Error(*Diagnostic); return; }
			Class->Snapshot = NewObject<URPGGraphFixtureSnapshot>(Class);
			for (const auto& Node : Plan.Nodes)
			{
				Class->Snapshot->NodeIds.Add(Node.Source->NodeGuid);
				Class->Snapshot->Values.Add(CastChecked<URPGGraphFixtureNode>(Node.Source)->GetNodeInfoAs<URPGGraphFixturePayload>()->Value);
			}
			for (const auto& Edge : Plan.Edges)
			{ Class->Snapshot->FromPins.Add(Edge.From->PinId); Class->Snapshot->ToPins.Add(Edge.To->PinId); }
		}
	};

	class FEditor : public FRPGGraphAssetEditor
	{
	public:
		virtual FName GetToolkitFName() const override { return TEXT("SharedGraphFixtureEditor"); }
		virtual FText GetBaseToolkitName() const override { return FText::FromString(TEXT("Shared Graph Fixture")); }
		virtual FString GetWorldCentricTabPrefix() const override { return TEXT("Fixture"); }
		virtual FLinearColor GetWorldCentricTabColorScale() const override { return FLinearColor::Blue; }
	protected:
		virtual FName GetMainGraphName() const override { return TEXT("FixtureFlow"); }
		virtual FName GetEventGraphName() const override { return TEXT("FixtureEvents"); }
		virtual TSubclassOf<UEdGraphSchema> GetMainGraphSchema() const override { return URPGGraphFixtureSchema::StaticClass(); }
	};

	struct FFixture
	{
		TStrongObjectPtr<URPGGraphFixtureBlueprint> Blueprint;
		TSharedPtr<FEditor> Editor;
		UEdGraph* Graph = nullptr;
		FString Clipboard;
		FFixture(bool bOpen = false)
		{
			FPlatformApplicationMisc::ClipboardPaste(Clipboard);
			FKismetCompilerContext::RegisterCompilerForBP(URPGGraphFixtureBlueprint::StaticClass(),
				[](UBlueprint* BP, FCompilerResultsLog& Log, const FKismetCompilerOptions& Options)
				{ return MakeShared<FCompiler>(BP, Log, Options); });
			const FName Name = MakeUniqueObjectName(GetTransientPackage(), URPGGraphFixtureBlueprint::StaticClass(), TEXT("GraphFixture"));
			Blueprint.Reset(CastChecked<URPGGraphFixtureBlueprint>(FKismetEditorUtilities::CreateBlueprint(
				UObject::StaticClass(), GetTransientPackage(), Name, BPTYPE_Normal, URPGGraphFixtureBlueprint::StaticClass(),
				URPGGraphFixtureGeneratedClass::StaticClass(), TEXT("SharedGraphFixture"))));
			Graph = FBlueprintEditorUtils::CreateNewGraph(Blueprint.Get(), TEXT("FixtureFlow"),
				UEdGraph::StaticClass(), URPGGraphFixtureSchema::StaticClass());
			FBlueprintEditorUtils::AddUbergraphPage(Blueprint.Get(), Graph);
			Graph->SetFlags(RF_Transactional);
			Graph->GetSchema()->CreateDefaultNodesForGraph(*Graph);
			if (bOpen)
			{
				Editor = MakeShared<FEditor>();
				Editor->InitBlueprintEditor(EToolkitMode::Standalone, nullptr, { Blueprint.Get() }, false);
				Editor->CreateWorkingGraphWidget();
			}
		}
		~FFixture()
		{
			if (Editor) { GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->CloseAllEditorsForAsset(Blueprint.Get()); Editor.Reset(); }
			FPlatformApplicationMisc::ClipboardCopy(*Clipboard);
		}
		URPGGraphFixtureNode* Add()
		{
			FRPGNewNodeAction Action(FText(), FText(), FText(), URPGGraphFixtureNode::StaticClass());
			return CastChecked<URPGGraphFixtureNode>(Action.PerformAction(Graph, nullptr, FVector2D(200, 0)));
		}
	};
	FString Text(const TSharedRef<SWidget>& Widget)
	{
		FString Result;
		if (Widget->GetType() == TEXT("STextBlock")) { Result = StaticCastSharedRef<STextBlock>(Widget)->GetText().ToString(); }
		for (int32 Index = 0; Index < Widget->GetChildren()->Num(); ++Index) { Result += Text(Widget->GetChildren()->GetChildAt(Index)); }
		return Result;
	}
}
using namespace RPGGraphFrameworkTests;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGGraphTopologyTest, "IronicRPG.RPGGraphEditor.Topology.SecondConsumerAndPolicies",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRPGGraphTopologyTest::RunTest(const FString&)
{
	FFixture F;
	auto* Node = F.Add();
	auto* Extra = Node->CreateRPGGraphPin(EGPD_Input, TEXT("OtherInput"));
	F.Graph->Nodes[0]->Pins[0]->MakeLinkTo(Extra);
	FRPGGraphCompilationPlan Plan;
	FString Diagnostic;
	auto Settings = Policy();
	TestTrue(TEXT("Neutral graph compiles"), FRPGGraphCompiler::BuildTopology(F.Graph, Settings, Plan, Diagnostic));
	TestEqual(TEXT("Exact second input retained"), Plan.Edges[0].To, Extra);
	Settings.bAllowMultipleInputs = false;
	TestFalse(TEXT("Single-input adapter rejects it"), FRPGGraphCompiler::BuildTopology(F.Graph, Settings, Plan, Diagnostic));
	TestTrue(TEXT("No partial result on error"), Plan.Nodes.IsEmpty());
	Settings = Policy();
	auto* Other = F.Add(); F.Graph->Nodes[0]->Pins[0]->MakeLinkTo(Other->Pins[0]);
	TestFalse(TEXT("Default single target rejects fanout"), FRPGGraphCompiler::BuildTopology(F.Graph, Settings, Plan, Diagnostic));
	Settings.bAllowOutputFanOut = true;
	TestTrue(TEXT("Fanout is an explicit policy"), FRPGGraphCompiler::BuildTopology(F.Graph, Settings, Plan, Diagnostic));
	TestEqual(TEXT("Two destinations retained"), Plan.Edges.Num(), 2);
	const FGuid Saved = Other->NodeGuid;
	Other->NodeGuid = Node->NodeGuid;
	TestFalse(TEXT("Duplicate identities rejected"), FRPGGraphCompiler::BuildTopology(F.Graph, Settings, Plan, Diagnostic));
	Other->NodeGuid = Saved;
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGGraphHostTest, "IronicRPG.RPGGraphEditor.Host.DetailsClipboardAndUndo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRPGGraphHostTest::RunTest(const FString&)
{
	FFixture F(true);
	auto Widget = F.Editor->CreateWorkingGraphWidget();
	auto* Node = F.Add();
	TStrongObjectPtr<URPGGraphFixturePayload> Payload(Node->GetNodeInfoAs<URPGGraphFixturePayload>());
	auto Visual = Node->CreateVisualWidget();
	GEditor->UndoTransaction();
	TestFalse(TEXT("One Undo removes creation"), F.Graph->Nodes.Contains(Node));
	Visual->UpdateGraphNode();
	GEditor->RedoTransaction();
	TestTrue(TEXT("One Redo restores creation"), F.Graph->Nodes.Contains(Node));
	TestEqual(TEXT("Same payload restored"), Node->GetNodeInfoAs<URPGGraphFixturePayload>(), Payload.Get());
	Widget->SetNodeSelection(Node, true);
	F.Editor->GetInspector()->Tick(FGeometry(), FPlatformTime::Seconds(), 0.01f);
	F.Editor->GetInspector()->GetPropertyView()->Tick(FGeometry(), FPlatformTime::Seconds(), 0.01f);
	TestTrue(TEXT("Neutral payload in native Inspector"), F.Editor->GetInspector()->GetPropertyView()->GetSelectedObjects().Contains(Payload.Get()));
	{
		FScopedTransaction Transaction(FText::FromString(TEXT("Edit neutral payload")));
		Payload->Modify(); Payload->Value = 73;
		FPropertyChangedEvent Event(FindFProperty<FProperty>(Payload->GetClass(), TEXT("Value")));
		Payload->PostEditChangeProperty(Event);
	}
	TestTrue(TEXT("Same visual refreshes for arbitrary UObject"), Text(Visual.ToSharedRef()).Contains(TEXT("73")));
	GEditor->UndoTransaction();
	TestEqual(TEXT("One Undo restores property"), Payload->Value, 7);
	GEditor->RedoTransaction();
	TestEqual(TEXT("One Redo restores property"), Payload->Value, 73);
	Widget->SetNodeSelection(Node, true); // Transactions intentionally clear graph selection.
	UObject* OriginalOuter = Payload->GetOuter();
	F.Editor->CopySelectedNodes();
	TestEqual(TEXT("Copy preserves source object path"), Payload->GetOuter(), OriginalOuter);
	F.Editor->PasteNodesHere(FVector2D(500, 0));
	TestEqual(TEXT("Paste adds one node"), F.Graph->Nodes.Num(), 3);
	auto* Copy = CastChecked<URPGGraphFixtureNode>(F.Graph->Nodes.Last());
	auto* CopyPayload = Copy->GetNodeInfoAs<URPGGraphFixturePayload>();
	if (!TestNotNull(TEXT("Payload serialized through clipboard"), CopyPayload)) { return false; }
	TestTrue(TEXT("Payload not shared"), CopyPayload != Payload.Get());
	TestEqual(TEXT("Payload value preserved"), CopyPayload->Value, 73);
	TestTrue(TEXT("Node identity regenerated"), Copy->NodeGuid != Node->NodeGuid);
	TestTrue(TEXT("Pin identity regenerated"), Copy->Pins[0]->PinId != Node->Pins[0]->PinId);
	CopyPayload->Value = 9;
	TestEqual(TEXT("Editing copy leaves source unchanged"), Payload->Value, 73);
	GEditor->UndoTransaction(); TestEqual(TEXT("One Undo removes paste"), F.Graph->Nodes.Num(), 2);
	GEditor->RedoTransaction(); TestEqual(TEXT("One Redo restores paste"), F.Graph->Nodes.Num(), 3);
	Widget->ClearSelectionSet(); Widget->SetNodeSelection(Copy, true);
	F.Editor->DeleteSelectedNodes(); TestEqual(TEXT("Delete removes copy"), F.Graph->Nodes.Num(), 2);
	GEditor->UndoTransaction(); TestEqual(TEXT("One Undo restores delete"), F.Graph->Nodes.Num(), 3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGGraphBindingTest, "IronicRPG.RPGGraphEditor.Binding.IndependentEventsAndCompile",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRPGGraphBindingTest::RunTest(const FString&)
{
	FFixture F;
	auto* Node = F.Add(); F.Graph->Nodes[0]->Pins[0]->MakeLinkTo(Node->Pins[0]);
	auto* Event = Node->CreateOrFocusCustomEvent(Node->CreateCallableBindingName());
	if (!TestNotNull(TEXT("Typed custom event"), Event)) { return false; }
	TestEqual(TEXT("Domain event graph"), Event->GetGraph()->GetFName(), FName(TEXT("FixtureEvents")));
	TestTrue(TEXT("Typed pin"), Event->FindPin(TEXT("FixtureValue"))->PinType.PinCategory == UEdGraphSchema_K2::PC_Int);
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(F.Blueprint.Get());
	FKismetEditorUtilities::CompileBlueprint(F.Blueprint.Get());
	TestEqual(TEXT("Neutral Blueprint compiled"), F.Blueprint->Status, BS_UpToDate);
	const auto* Class = CastChecked<URPGGraphFixtureGeneratedClass>(F.Blueprint->GeneratedClass);
	if (!TestNotNull(TEXT("Domain snapshot compiled through shared topology"), Class->Snapshot.Get())) { return false; }
	TestEqual(TEXT("Two payloads exported"), Class->Snapshot->Values.Num(), 2);
	TestEqual(TEXT("One edge exported"), Class->Snapshot->ToPins.Num(), 1);
	GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->CloseAllEditorsForAsset(F.Blueprint.Get());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGGraphPersistenceTest, "IronicRPG.RPGGraphEditor.Persistence.CompiledPayloadColdRoundtrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRPGGraphPersistenceTest::RunTest(const FString&)
{
	const FString Directory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation/SharedGraph"));
	IFileManager::Get().MakeDirectory(*Directory, true);
	FPackageName::RegisterMountPoint(TEXT("/SharedGraphTest/"), Directory + TEXT("/"));
	const FString Id = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString PackageName = TEXT("/SharedGraphTest/") + Id;
	const FString Filename = Directory / (Id + TEXT(".uasset"));
	const FString ObjectPath = PackageName + TEXT(".Snapshot");
	FGuid Expected;
	{
		FFixture F; auto* Node = F.Add(); Node->GetNodeInfoAs<URPGGraphFixturePayload>()->Value = 87;
		Expected = Node->NodeGuid;
		FKismetEditorUtilities::CompileBlueprint(F.Blueprint.Get());
		auto* Package = CreatePackage(*PackageName);
		auto* Snapshot = DuplicateObject<URPGGraphFixtureSnapshot>(
			CastChecked<URPGGraphFixtureGeneratedClass>(F.Blueprint->GeneratedClass)->Snapshot, Package, TEXT("Snapshot"));
		Snapshot->SetFlags(RF_Public | RF_Standalone);
		FSavePackageArgs Args; Args.TopLevelFlags = RF_Public | RF_Standalone; Args.SaveFlags = SAVE_BulkDataByReference;
		TestTrue(TEXT("Compiled snapshot saved"), UPackage::SavePackage(Package, Snapshot, *Filename, Args));
		Snapshot->ClearFlags(RF_Standalone); Package->SetDirtyFlag(false);
	}
	CollectGarbage(RF_NoFlags);
	TestNull(TEXT("Snapshot package really unloaded"), FindObject<UPackage>(nullptr, *PackageName));
	auto* Reloaded = LoadObject<URPGGraphFixtureSnapshot>(nullptr, *ObjectPath);
	if (TestNotNull(TEXT("Compiled snapshot cold loaded"), Reloaded))
	{
		TestEqual(TEXT("Payload persisted"), Reloaded->Values.Last(), 87);
		TestEqual(TEXT("Stable node identity persisted"), Reloaded->NodeIds.Last(), Expected);
		Reloaded->ClearFlags(RF_Standalone);
	}
	CollectGarbage(RF_NoFlags);
	IFileManager::Get().Delete(*Filename);
	FPackageName::UnRegisterMountPoint(TEXT("/SharedGraphTest/"), Directory + TEXT("/"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGGraphRerouteTest, "IronicRPG.RPGGraphEditor.Topology.RerouteFailuresAndEntryPolicy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRPGGraphRerouteTest::RunTest(const FString&)
{
	FFixture F; auto* Node = F.Add();
	FRPGNewNodeAction Action(FText(), FText(), FText(), URPGGraphNodeKnot::StaticClass());
	auto* Knot = CastChecked<URPGGraphNodeKnot>(Action.PerformAction(F.Graph, nullptr, FVector2D(100, 0)));
	F.Graph->Nodes[0]->Pins[0]->MakeLinkTo(Knot->GetInputPin());
	FRPGGraphCompilationPlan Plan; FString Diagnostic; auto Settings = Policy();
	TestFalse(TEXT("Dangling reroute rejected"), FRPGGraphCompiler::BuildTopology(F.Graph, Settings, Plan, Diagnostic));
	Knot->GetOutputPin()->MakeLinkTo(Node->Pins[0]);
	TestTrue(TEXT("Reroute resolved"), FRPGGraphCompiler::BuildTopology(F.Graph, Settings, Plan, Diagnostic));
	TestEqual(TEXT("Structural reroute not exported"), Plan.Nodes.Num(), 2);
	TestEqual(TEXT("Real input preserved"), Plan.Edges[0].To, Node->Pins[0]);
	F.Graph->GetSchema()->CreateDefaultNodesForGraph(*F.Graph);
	TestFalse(TEXT("Two entries rejected by default"), FRPGGraphCompiler::BuildTopology(F.Graph, Settings, Plan, Diagnostic));
	Settings.bRequireSingleEntry = false;
	TestTrue(TEXT("Multiple entry domains supported"), FRPGGraphCompiler::BuildTopology(F.Graph, Settings, Plan, Diagnostic));
	TestEqual(TEXT("Both entries retained"), Plan.Entries.Num(), 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGGraphIsolationTest, "IronicRPG.RPGGraphEditor.Host.DialogueCoexistenceAndSchemaIsolation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRPGGraphIsolationTest::RunTest(const FString&)
{
	// Optional host-project acceptance fixture; no compile-time Narrative dependency is required.
	if (!FPackageName::DoesPackageExist(TEXT("/Game/DBP_DialogueBlueprint")))
	{ AddWarning(TEXT("Host-project Dialogue fixture is absent; coexistence acceptance was skipped.")); return true; }
	auto* Dialogue = LoadObject<UBlueprint>(nullptr, TEXT("/Game/DBP_DialogueBlueprint.DBP_DialogueBlueprint"));
	if (!TestNotNull(TEXT("Existing project Dialogue loaded"), Dialogue)) { return false; }
	auto* DialogueGraph = FRPGGraphEditorUtils::GetGraphByName(Dialogue, TEXT("DialogueGraph"));
	if (!TestNotNull(TEXT("Existing flow graph"), DialogueGraph)) { return false; }
	TArray<FGuid> Before;
	for (const UEdGraphNode* Node : DialogueGraph->Nodes) { Before.Add(Node->NodeGuid); }
	auto* Editors = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
	const bool bAlreadyOpen = Editors->FindEditorForAsset(Dialogue, false) != nullptr;
	Editors->OpenEditorForAsset(Dialogue);
	{
		FFixture F; auto* Node = F.Add();
		auto* Extra = FBlueprintEditorUtils::CreateNewGraph(F.Blueprint.Get(), TEXT("AnotherFlow"),
			UEdGraph::StaticClass(), URPGGraphFixtureSchema::StaticClass());
		FBlueprintEditorUtils::AddUbergraphPage(F.Blueprint.Get(), Extra);
		F.Editor = MakeShared<FEditor>();
		F.Editor->InitBlueprintEditor(EToolkitMode::Standalone, nullptr, { F.Blueprint.Get() }, false);
		auto Widget = F.Editor->CreateWorkingGraphWidget();
		Widget->SetNodeSelection(Node, true); F.Editor->CopySelectedNodes();
		FString Clipboard; FPlatformApplicationMisc::ClipboardPaste(Clipboard);
		TestFalse(TEXT("Dialogue refuses foreign node classes before importing"), FEdGraphUtilities::CanImportNodesFromText(DialogueGraph, Clipboard));
		TestEqual(TEXT("Different main name retained"), F.Editor->GetWorkingGraph()->GetFName(), FName(TEXT("FixtureFlow")));
		TestEqual(TEXT("Unrelated graph is not pruned"), FRPGGraphEditorUtils::GetGraphByName(F.Blueprint.Get(), TEXT("AnotherFlow")), Extra);
		F.Editor->GetOrCreateSharedEventGraph();
		TestNotNull(TEXT("Independent event graph"), FRPGGraphEditorUtils::GetGraphByName(F.Blueprint.Get(), TEXT("FixtureEvents")));
		TestNull(TEXT("No forced Dialogue event graph"), FRPGGraphEditorUtils::GetGraphByName(F.Blueprint.Get(), TEXT("DialogueEventGraph")));
		FKismetEditorUtilities::CompileBlueprint(Dialogue);
		TestEqual(TEXT("Existing Dialogue still compiles"), Dialogue->Status, BS_UpToDate);
		TArray<FGuid> After;
		for (const UEdGraphNode* Existing : DialogueGraph->Nodes) { After.Add(Existing->NodeGuid); }
		TestTrue(TEXT("Dialogue node topology retained"), Before == After);
	}
	if (!bAlreadyOpen) { Editors->CloseAllEditorsForAsset(Dialogue); }
	return true;
}
#endif
