// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Assets/QuestBlueprintFactory.h"
#include "Assets/QuestAssetEditor.h"
#include "Quest.h"
#include "QuestBlueprint.h"
#include "QuestGraph.h"
#include "QuestNodeInfo.h"
#include "Narrative/Dialogue.h"
#include "Tests/QuestObjectiveTestTypes.h"
#include "PropertyHandle.h"
#include "IDetailCustomization.h"
#include "DetailLayoutBuilder.h"
#include "QuestGraphSchema.h"
#include "Nodes/QuestGraphNode.h"
#include "Nodes/RPGGraphNodeKnot.h"
#include "RPGGraphEditorUtils.h"
#include "Compiler/RPGGraphCompiler.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "AssetToolsModule.h"
#include "AssetTypeActions/AssetTypeActions_Blueprint.h"
#include "Editor.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "GraphEditor.h"
#include "SKismetInspector.h"
#include "IDetailsView.h"
#include "ScopedTransaction.h"
#include "HAL/PlatformApplicationMisc.h"
#include "EdGraphUtilities.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/SavePackage.h"
#include "UObject/Package.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/ScopeExit.h"
#include "HAL/FileManager.h"
#include "Objectives/QuestObjectiveDefeatEnemyGroup.h"
#include "Characters/EnemyGroup.h"
#include "Kismet2/CompilerResultsLog.h"

namespace QuestAuthoringTests
{
	struct FFixture
	{
		TStrongObjectPtr<UQuestBlueprintFactory> Factory{ NewObject<UQuestBlueprintFactory>() };
		TStrongObjectPtr<UQuestBlueprint> Blueprint;
		FString Clipboard;
		FFixture(UObject* Outer = GetTransientPackage(), FName Name = NAME_None)
		{
			FPlatformApplicationMisc::ClipboardPaste(Clipboard);
			if (Name.IsNone()) { Name = MakeUniqueObjectName(Outer, UQuestBlueprint::StaticClass(), TEXT("QuestTest")); }
			Blueprint.Reset(CastChecked<UQuestBlueprint>(Factory->FactoryCreateNew(UQuestBlueprint::StaticClass(), Outer, Name,
				RF_Public | RF_Standalone | RF_Transactional, nullptr, GWarn, TEXT("QuestAuthoringTest"))));
		}
		~FFixture()
		{
			GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->CloseAllEditorsForAsset(Blueprint.Get());
			Blueprint->ClearFlags(RF_Standalone);
			FPlatformApplicationMisc::ClipboardCopy(*Clipboard);
		}
		UEdGraph* Graph() const { return FRPGGraphEditorUtils::GetGraphByName(Blueprint.Get(), UQuestBlueprint::QuestGraphName); }
		UQuestObjectiveGroupGraphNode* AddGroup()
		{
			FGraphContextMenuBuilder Menu(Graph()); Graph()->GetSchema()->GetGraphContextActions(Menu);
			for (int32 Index = 0; Index < Menu.GetNumActions(); ++Index)
			{
				const auto Action = StaticCastSharedPtr<FRPGNewNodeAction>(Menu.GetSchemaAction(Index));
				if (Action->NodeClass == UQuestObjectiveGroupGraphNode::StaticClass())
				{ return CastChecked<UQuestObjectiveGroupGraphNode>(Action->PerformAction(Graph(), nullptr, FVector2D(200, 0))); }
			}
			return nullptr;
		}
		UQuestEndGraphNode* AddEnd()
		{
			FGraphContextMenuBuilder Menu(Graph()); Graph()->GetSchema()->GetGraphContextActions(Menu);
			for (int32 Index = 0; Index < Menu.GetNumActions(); ++Index)
			{
				const auto Action = StaticCastSharedPtr<FRPGNewNodeAction>(Menu.GetSchemaAction(Index));
				if (Action->NodeClass == UQuestEndGraphNode::StaticClass())
				{ return CastChecked<UQuestEndGraphNode>(Action->PerformAction(Graph(), nullptr, FVector2D(300, 0))); }
			}
			return nullptr;
		}
	};
}
using namespace QuestAuthoringTests;

namespace QuestAuthoringTests
{
	struct FObjectiveDetailsState
	{
		TSharedPtr<IPropertyHandle> Handle;
	};
	class FObjectiveDetailsProbe : public IDetailCustomization
	{
	public:
		explicit FObjectiveDetailsProbe(TSharedRef<FObjectiveDetailsState> InState) : State(InState) {}
		virtual void CustomizeDetails(IDetailLayoutBuilder& Builder) override
		{ State->Handle = Builder.GetProperty(GET_MEMBER_NAME_CHECKED(UQuestObjectiveGroupNodeInfo, Objectives)); }
	private:
		TSharedRef<FObjectiveDetailsState> State;
	};

	UQuestObjectiveTest* AddObjective(UQuestObjectiveGroupNodeInfo* Info, bool bOptional = false)
	{
		auto* Goal = NewObject<UQuestObjectiveTest>(Info, NAME_None, RF_Transactional);
		Goal->DisplayName = FText::FromString(bOptional ? TEXT("Find letter") : TEXT("Collect medicine"));
		Goal->Requirement = bOptional ? EQuestObjectiveRequirement::Optional : EQuestObjectiveRequirement::Required;
		Goal->Settings = NewObject<UQuestObjectiveTestSettings>(Goal, NAME_None, RF_Transactional);
		Info->Objectives.Add(Goal);
		return Goal;
	}
	const FQuestCompiledNode* FindCompiled(const UQuestGraph* Graph, const UEdGraphNode* Node)
	{
		return Graph ? Graph->Nodes.FindByPredicate([Node](const auto& Item) { return Item.NodeGuid == Node->NodeGuid; }) : nullptr;
	}
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQuestPlayDialogueAuthoring, "IronicRPG.Quest.Editor.PlayDialogue",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQuestPlayDialogueAuthoring::RunTest(const FString&)
{
	FFixture F;
	UEdGraph* Graph = F.Graph();
	UEdGraphNode* Start = Graph->Nodes[0];
	FGraphContextMenuBuilder Menu(Graph);
	Graph->GetSchema()->GetGraphContextActions(Menu);
	UQuestPlayDialogueGraphNode* Play = nullptr;
	for (int32 Index = 0; Index < Menu.GetNumActions(); ++Index)
	{
		const auto Action = StaticCastSharedPtr<FRPGNewNodeAction>(Menu.GetSchemaAction(Index));
		if (Action->NodeClass == UQuestPlayDialogueGraphNode::StaticClass())
		{
			Play = CastChecked<UQuestPlayDialogueGraphNode>(Action->PerformAction(Graph, nullptr, FVector2D(150, 0)));
			break;
		}
	}
	if (!TestNotNull(TEXT("Play Dialogue context action creates its node"), Play)) { return false; }
	auto* Info = Play->GetNodeInfoAs<UQuestPlayDialogueNodeInfo>();
	if (!TestNotNull(TEXT("Play Dialogue owns editable settings"), Info)) { return false; }
	TestEqual(TEXT("Auto is the default"), Info->StartMode, EDialogueStartMode::Auto);
	Info->StartMode = EDialogueStartMode::Default;
	Info->DialogueClass = UDialogue::StaticClass();
	auto* End = F.AddEnd();
	if (!TestNotNull(TEXT("Quest End"), End)) { return false; }
	TestTrue(TEXT("Start can reach Play Dialogue"), Graph->GetSchema()->TryCreateConnection(Start->Pins[0], Play->Pins[0]));
	TestTrue(TEXT("Completed can continue to Quest End"), Graph->GetSchema()->TryCreateConnection(Play->Pins[1], End->Pins[0]));
	FKismetEditorUtilities::CompileBlueprint(F.Blueprint.Get());

	const UQuestGraph* Compiled = F.Blueprint->GeneratedClass->GetDefaultObject<UQuest>()->GetRuntimeGraph();
	const auto* Node = FindCompiled(Compiled, Play);
	if (!TestNotNull(TEXT("Play Dialogue is exported"), Node)) { return false; }
	TestTrue(TEXT("Failed output is optional"), Compiled->bIsFlowComplete);
	TestEqual(TEXT("Dialogue class is exported"), Node->DialogueClass.Get(), UDialogue::StaticClass());
	TestEqual(TEXT("Default mode is exported"), Node->DialogueStart.Mode, EDialogueStartMode::Default);
	if (TestEqual(TEXT("One route"), Node->Transitions.Num(), 1))
	{
		TestEqual(TEXT("Completed is the normal route"), Node->Transitions[0].Output, EQuestFlowOutput::Next);
		TestEqual(TEXT("The normal route leads to End"), Node->Transitions[0].TargetNodeGuid, End->NodeGuid);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQuestFactoryTest, "IronicRPG.Quest.Editor.FactoryAndQuestOnlyMenu",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQuestFactoryTest::RunTest(const FString&)
{
	FFixture F;
	TestTrue(TEXT("Content Browser create entry enabled"), F.Factory->ShouldShowInNewMenu());
	TestEqual(TEXT("Independent asset class"), F.Factory->SupportedClass.Get(), UQuestBlueprint::StaticClass());
	TestEqual(TEXT("UQuest parent"), F.Blueprint->ParentClass.Get(), UQuest::StaticClass());
	TestEqual(TEXT("New asset compiled successfully"), F.Blueprint->Status, BS_UpToDate);
	TestTrue(TEXT("Stable Blueprint identity initialized by engine"), F.Blueprint->GetBlueprintGuid().IsValid());
	TestTrue(TEXT("Typed generated class"), Cast<UQuestBlueprintGeneratedClass>(F.Blueprint->GeneratedClass) != nullptr);
	TestTrue(TEXT("Concrete UQuest definition"), F.Blueprint->GeneratedClass->GetDefaultObject()->IsA<UQuest>());
	TestNotNull(TEXT("First compile produces runtime data"), F.Blueprint->GeneratedClass->GetDefaultObject<UQuest>()->GetRuntimeGraph());
	if (!TestNotNull(TEXT("Main Quest graph"), F.Graph())) { return false; }
	TestTrue(TEXT("Quest schema"), F.Graph()->GetSchema()->IsA<UQuestGraphSchema>());
	TestFalse(TEXT("Main graph cannot be deleted"), F.Graph()->bAllowDeletion);
	TestEqual(TEXT("Exactly one default Start"), F.Graph()->Nodes.Num(), 1);
	TestTrue(TEXT("Quest-specific start class"), F.Graph()->Nodes[0]->IsA<UQuestStartGraphNode>());
	TestFalse(TEXT("Start cannot delete"), F.Graph()->Nodes[0]->CanUserDeleteNode());
	TestFalse(TEXT("Start cannot duplicate"), F.Graph()->Nodes[0]->CanDuplicateNode());
	TestNotNull(TEXT("Quest-specific K2 event graph"), FRPGGraphEditorUtils::GetGraphByName(F.Blueprint.Get(), UQuestBlueprint::QuestEventGraphName));
	TestNull(TEXT("No Dialogue graph"), FRPGGraphEditorUtils::GetGraphByName(F.Blueprint.Get(), TEXT("DialogueGraph")));
	FGraphContextMenuBuilder Menu(F.Graph()); F.Graph()->GetSchema()->GetGraphContextActions(Menu);
	TestEqual(TEXT("Group, Play Dialogue, End and structural reroute"), Menu.GetNumActions(), 4);
	for (int32 Index = 0; Index < Menu.GetNumActions(); ++Index)
	{
		const auto Action = StaticCastSharedPtr<FRPGNewNodeAction>(Menu.GetSchemaAction(Index));
		TestTrue(TEXT("Every menu action belongs to Quest or common reroute"),
			Action->NodeClass == UQuestEndGraphNode::StaticClass() || Action->NodeClass == URPGGraphNodeKnot::StaticClass() ||
			Action->NodeClass == UQuestObjectiveGroupGraphNode::StaticClass() || Action->NodeClass == UQuestPlayDialogueGraphNode::StaticClass());
	}
	const auto Actions = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools")).Get()
		.GetAssetTypeActionsForClass(UQuestBlueprint::StaticClass()).Pin();
	TestTrue(TEXT("Content Browser actions registered"), Actions.IsValid() && Actions->GetSupportedClass() == UQuestBlueprint::StaticClass());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQuestCompileTest, "IronicRPG.Quest.Editor.ConnectionCompileAndCookableSnapshot",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQuestCompileTest::RunTest(const FString&)
{
	FFixture F; auto* End = F.AddEnd(); if (!TestNotNull(TEXT("Create End via real menu"), End)) { return false; }
	End->GetNodeInfoAs<UQuestNodeInfo>()->Notes = FText::FromString(TEXT("Quest end note"));
	FRPGNewNodeAction Reroute(FText(), FText(), FText(), URPGGraphNodeKnot::StaticClass());
	auto* Knot = CastChecked<URPGGraphNodeKnot>(Reroute.PerformAction(F.Graph(), nullptr, FVector2D(100, 0)));
	TestTrue(TEXT("Start to reroute"), F.Graph()->GetSchema()->TryCreateConnection(F.Graph()->Nodes[0]->Pins[0], Knot->GetInputPin()));
	TestTrue(TEXT("Reroute to End"), F.Graph()->GetSchema()->TryCreateConnection(Knot->GetOutputPin(), End->Pins[0]));
	FKismetEditorUtilities::CompileBlueprint(F.Blueprint.Get());
	TestEqual(TEXT("Quest compiles"), F.Blueprint->Status, BS_UpToDate);
	const auto* Definition = F.Blueprint->GeneratedClass->GetDefaultObject<UQuest>();
	const UQuestGraph* Compiled = Definition->GetRuntimeGraph();
	if (!TestNotNull(TEXT("Dedicated runtime graph"), Compiled)) { return false; }
	TestEqual(TEXT("Reroute omitted"), Compiled->Nodes.Num(), 2);
	TestEqual(TEXT("Entry identity"), Compiled->EntryNodeGuid, F.Graph()->Nodes[0]->NodeGuid);
	TestEqual(TEXT("Start reaches End"), Compiled->Nodes[0].NextNodeGuid, End->NodeGuid);
	TestEqual(TEXT("End kind"), Compiled->Nodes[1].NodeType, EQuestNodeType::End);
	TestEqual(TEXT("Notes exported"), Compiled->Nodes[1].Notes.ToString(), FString(TEXT("Quest end note")));
	TestFalse(TEXT("End has no successor"), Compiled->Nodes[1].NextNodeGuid.IsValid());
	TStrongObjectPtr<UQuest> Instance(NewObject<UQuest>(GetTransientPackage(), F.Blueprint->GeneratedClass));
	TestEqual(TEXT("Instance resolves its generated class graph"), Instance->GetRuntimeGraph(), Compiled);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQuestEditorTest, "IronicRPG.Quest.Editor.OpenDetailsClipboardAndUndoRedo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQuestEditorTest::RunTest(const FString&)
{
	FFixture F;
	GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->OpenEditorForAsset(F.Blueprint.Get());
	auto* Instance = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->FindEditorForAsset(F.Blueprint.Get(), false);
	if (!TestNotNull(TEXT("Asset action opens editor"), Instance)) { return false; }
	TestEqual(TEXT("Dedicated adapter"), Instance->GetEditorName(), FName(TEXT("QuestAssetEditor")));
	auto* Editor = static_cast<FQuestAssetEditor*>(Instance);
	auto Widget = Editor->CreateWorkingGraphWidget();
	auto* End = F.AddEnd(); if (!End) { return false; }
	TStrongObjectPtr<UQuestNodeInfo> Info(End->GetNodeInfoAs<UQuestNodeInfo>());
	auto Visual = End->CreateVisualWidget();
	GEditor->UndoTransaction(); TestEqual(TEXT("Single Undo removes End"), F.Graph()->Nodes.Num(), 1);
	Visual->UpdateGraphNode();
	GEditor->RedoTransaction(); TestEqual(TEXT("Single Redo restores End"), F.Graph()->Nodes.Num(), 2);
	TestEqual(TEXT("Payload identity retained"), End->GetNodeInfoAs<UQuestNodeInfo>(), Info.Get());
	Widget->SetNodeSelection(End, true);
	Editor->GetInspector()->Tick(FGeometry(), FPlatformTime::Seconds(), 0.01f);
	Editor->GetInspector()->GetPropertyView()->Tick(FGeometry(), FPlatformTime::Seconds(), 0.01f);
	TestTrue(TEXT("Quest payload in shared Details"), Editor->GetInspector()->GetPropertyView()->GetSelectedObjects().Contains(Info.Get()));
	Info->Notes = FText::FromString(TEXT("Independent copy"));
	Editor->CopySelectedNodes(); Editor->PasteNodesHere(FVector2D(600, 0));
	TestEqual(TEXT("End pasted"), F.Graph()->Nodes.Num(), 3);
	auto* Copy = CastChecked<UQuestEndGraphNode>(F.Graph()->Nodes.Last());
	TestTrue(TEXT("Copied Quest payload independent"), Copy->GetNodeInfoObject() != Info.Get());
	TestEqual(TEXT("Copied text"), Copy->GetNodeInfoAs<UQuestNodeInfo>()->Notes.ToString(), Info->Notes.ToString());
	GEditor->UndoTransaction(); TestEqual(TEXT("Single Undo removes paste"), F.Graph()->Nodes.Num(), 2);
	GEditor->RedoTransaction(); TestEqual(TEXT("Single Redo restores paste"), F.Graph()->Nodes.Num(), 3);
	Widget->ClearSelectionSet(); Widget->SetNodeSelection(Copy, true); Editor->DeleteSelectedNodes();
	TestEqual(TEXT("End deleted"), F.Graph()->Nodes.Num(), 2);
	GEditor->UndoTransaction(); TestEqual(TEXT("Single Undo restores deletion"), F.Graph()->Nodes.Num(), 3);
	FKismetEditorUtilities::CompileBlueprint(F.Blueprint.Get());
	TestEqual(TEXT("Edited Quest compiles"), F.Blueprint->Status, BS_UpToDate);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQuestIsolationTest, "IronicRPG.Quest.Editor.DialogueIsolationAndCoexistence",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQuestIsolationTest::RunTest(const FString&)
{
	FFixture F;
	const UPackage* ExistingPackage = FindPackage(nullptr, TEXT("/Game/DBP_DialogueBlueprint"));
	const bool bWasDirty = ExistingPackage && ExistingPackage->IsDirty();
	auto* Dialogue = LoadObject<UBlueprint>(nullptr, TEXT("/Game/DBP_DialogueBlueprint.DBP_DialogueBlueprint"));
	if (!TestNotNull(TEXT("Existing Dialogue fixture"), Dialogue)) { return false; }
	// Compiling this read-only fixture must not poison later clean-workspace authoring tests.
	ON_SCOPE_EXIT { Dialogue->GetOutermost()->SetDirtyFlag(bWasDirty); };
	auto* DialogueGraph = FRPGGraphEditorUtils::GetGraphByName(Dialogue, TEXT("DialogueGraph"));
	if (!TestNotNull(TEXT("Dialogue graph exists"), DialogueGraph)) { return false; }
	const int32 Count = DialogueGraph->Nodes.Num();
	const auto* QuestSchema = CastChecked<UQuestGraphSchema>(F.Graph()->GetSchema());
	UEdGraphNode* DialogueNode = nullptr;
	for (UEdGraphNode* Node : DialogueGraph->Nodes)
	{
		TestFalse(TEXT("Quest rejects every Dialogue node class"), QuestSchema->SupportsNodeClass(Node->GetClass()));
		if (Node->CanDuplicateNode()) { DialogueNode = Node; }
	}
	if (DialogueNode)
	{
		auto* RPGNode = Cast<URPGGraphNodeBase>(DialogueNode);
		UObject* Payload = RPGNode ? RPGNode->GetNodeInfoObject() : nullptr;
		UObject* OriginalOuter = Payload ? Payload->GetOuter() : nullptr;
		FString Serialized; DialogueNode->PrepareForCopying();
		FEdGraphUtilities::ExportNodesToText({ DialogueNode }, Serialized);
		if (Payload) { Payload->Rename(nullptr, OriginalOuter, REN_DontCreateRedirectors | REN_NonTransactional); }
		TestFalse(TEXT("Quest clipboard refuses Dialogue nodes"), FEdGraphUtilities::CanImportNodesFromText(F.Graph(), Serialized));
	}
	auto* End = F.AddEnd();
	TestFalse(TEXT("Dialogue refuses Quest nodes"), End->CanCreateUnderSpecifiedSchema(DialogueGraph->GetSchema()));
	auto* Editors = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>();
	const bool bAlreadyOpen = Editors->FindEditorForAsset(Dialogue, false) != nullptr;
	Editors->OpenEditorForAsset(Dialogue); Editors->OpenEditorForAsset(F.Blueprint.Get());
	FKismetEditorUtilities::CompileBlueprint(F.Blueprint.Get()); FKismetEditorUtilities::CompileBlueprint(Dialogue);
	TestEqual(TEXT("Quest compiles independently"), F.Blueprint->Status, BS_UpToDate);
	TestEqual(TEXT("Dialogue still compiles"), Dialogue->Status, BS_UpToDate);
	TestEqual(TEXT("Dialogue nodes unchanged"), DialogueGraph->Nodes.Num(), Count);
	if (!bAlreadyOpen) { Editors->CloseAllEditorsForAsset(Dialogue); }
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQuestTypeMappingTest, "IronicRPG.Quest.Editor.GenericBlueprintCreationUsesQuestTypes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQuestTypeMappingTest::RunTest(const FString&)
{
	const FName Name = MakeUniqueObjectName(GetTransientPackage(), UQuestBlueprint::StaticClass(), TEXT("QuestTypeMapping"));
	TStrongObjectPtr<UBlueprint> Blueprint(FKismetEditorUtilities::CreateBlueprint(UQuest::StaticClass(), GetTransientPackage(), Name,
		BPTYPE_Normal, TEXT("QuestTypeMappingTest")));
	if (!TestNotNull(TEXT("Generic engine path creates a Blueprint"), Blueprint.Get())) { return false; }
	TestTrue(TEXT("Quest Blueprint type selected"), Blueprint->IsA<UQuestBlueprint>());
	TestTrue(TEXT("Quest generated type selected"), Cast<UQuestBlueprintGeneratedClass>(Blueprint->GeneratedClass) != nullptr);
	TestEqual(TEXT("Generic creation compiles"), Blueprint->Status, BS_UpToDate);
	TestNotNull(TEXT("Graph exists without opening editor"), Blueprint->GeneratedClass->GetDefaultObject<UQuest>()->GetRuntimeGraph());
	Blueprint->ClearFlags(RF_Standalone);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQuestInvalidGraphTest, "IronicRPG.Quest.Editor.InvalidGraphReportsCompileError",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQuestInvalidGraphTest::RunTest(const FString&)
{
	FFixture F;
	auto* Extra = NewObject<UQuestStartGraphNode>(F.Graph());
	Extra->CreateNewGuid(); Extra->AllocateDefaultPins(); F.Graph()->AddNode(Extra);
	AddExpectedError(TEXT("Graph requires executable nodes and exactly one entry"), EAutomationExpectedErrorFlags::Contains, 0);
	FKismetEditorUtilities::CompileBlueprint(F.Blueprint.Get());
	TestEqual(TEXT("Corrupt duplicate start is rejected"), F.Blueprint->Status, BS_Error);
	F.Graph()->Nodes.Remove(Extra);
	FKismetEditorUtilities::CompileBlueprint(F.Blueprint.Get());
	TestEqual(TEXT("Valid graph can compile again"), F.Blueprint->Status, BS_UpToDate);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQuestColdLoadTest, "IronicRPG.Quest.Editor.BlueprintAndCompiledGraphColdRoundtrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQuestColdLoadTest::RunTest(const FString&)
{
	const FString Directory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation/QuestEditor"));
	IFileManager::Get().MakeDirectory(*Directory, true);
	FPackageName::RegisterMountPoint(TEXT("/QuestAuthoringTest/"), Directory + TEXT("/"));
	const FString Id = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString PackageName = TEXT("/QuestAuthoringTest/") + Id;
	const FString Filename = Directory / (Id + TEXT(".uasset"));
	const FString ObjectPath = PackageName + TEXT(".Quest");
	FGuid EndGuid; FGuid GroupGuid; FGuid ObjectiveId;
	{
		auto* Package = CreatePackage(*PackageName);
		FFixture F(Package, TEXT("Quest"));
		// Direct placement keeps the package out of the global Undo buffer before the cold-load assertion.
		auto* Group = NewObject<UQuestObjectiveGroupGraphNode>(F.Graph());
		Group->CreateNewGuid(); Group->AllocateDefaultPins(); F.Graph()->AddNode(Group); GroupGuid = Group->NodeGuid;
		auto* Info = Group->GetNodeInfoAs<UQuestObjectiveGroupNodeInfo>();
		Info->GroupName = FText::FromString(TEXT("Persistent stage"));
		auto* Goal = AddObjective(Info); Goal->TargetCount = 12; Goal->Settings->Value = 23; ObjectiveId = Goal->ObjectiveId;
		AddObjective(Info, true);
		auto* End = NewObject<UQuestEndGraphNode>(F.Graph());
		End->CreateNewGuid(); End->AllocateDefaultPins(); F.Graph()->AddNode(End); EndGuid = End->NodeGuid;
		End->GetNodeInfoAs<UQuestNodeInfo>()->Notes = FText::FromString(TEXT("Persisted note"));
		auto* Failure = NewObject<UQuestEndGraphNode>(F.Graph());
		Failure->CreateNewGuid(); Failure->AllocateDefaultPins(); F.Graph()->AddNode(Failure);
		Failure->GetNodeInfoAs<UQuestEndNodeInfo>()->Result = EQuestResult::Failed;
		F.Graph()->Nodes[0]->Pins[0]->MakeLinkTo(Group->Pins[0]);
		Group->Pins[1]->MakeLinkTo(End->Pins[0]); Group->Pins[2]->MakeLinkTo(End->Pins[0]);
		auto* Definition = F.Blueprint->GeneratedClass->GetDefaultObject<UQuest>();
		FindFProperty<FTextProperty>(UQuest::StaticClass(), TEXT("DisplayName"))->SetPropertyValue_InContainer(Definition,
			FText::FromString(TEXT("Quest fixture title")));
		FindFProperty<FTextProperty>(UQuest::StaticClass(), TEXT("Description"))->SetPropertyValue_InContainer(Definition,
			FText::FromString(TEXT("Quest fixture description")));
		FKismetEditorUtilities::CompileBlueprint(F.Blueprint.Get());
		TestEqual(TEXT("Saved Blueprint compiles"), F.Blueprint->Status, BS_UpToDate);
		// Simulate the original End payload format without changing its already-compiled success result.
		auto* Legacy = NewObject<UQuestNodeInfo>(End); Legacy->Notes = End->GetNodeInfoAs<UQuestNodeInfo>()->Notes;
		End->SetNodeInfoObject(Legacy);
		FSavePackageArgs Args; Args.TopLevelFlags = RF_Public | RF_Standalone; Args.SaveFlags = SAVE_BulkDataByReference;
		TestTrue(TEXT("Full Quest Blueprint saved"), UPackage::SavePackage(Package, F.Blueprint.Get(), *Filename, Args));
		F.Blueprint->GeneratedClass->ClearFlags(RF_Standalone);
		if (F.Blueprint->SkeletonGeneratedClass) { F.Blueprint->SkeletonGeneratedClass->ClearFlags(RF_Standalone); }
		Package->SetDirtyFlag(false);
	}
	FlushAsyncLoading(); CollectGarbage(RF_NoFlags);
	TestNull(TEXT("Quest package actually unloaded"), FindObject<UPackage>(nullptr, *PackageName));
	auto* Reloaded = LoadObject<UQuestBlueprint>(nullptr, *ObjectPath);
	if (TestNotNull(TEXT("Quest Blueprint cold loaded"), Reloaded))
	{
		const auto* Definition = Reloaded->GeneratedClass->GetDefaultObject<UQuest>();
		TestEqual(TEXT("Title persisted"), Definition->GetDisplayName().ToString(), FString(TEXT("Quest fixture title")));
		TestEqual(TEXT("Description persisted"), Definition->GetDescription().ToString(), FString(TEXT("Quest fixture description")));
		const UQuestGraph* Graph = Definition->GetRuntimeGraph();
		UEdGraph* Source = FRPGGraphEditorUtils::GetGraphByName(Reloaded, UQuestBlueprint::QuestGraphName);
		if (TestNotNull(TEXT("Compiled graph retained"), Graph) && TestNotNull(TEXT("Source graph retained"), Source))
		{
			TestEqual(TEXT("Four compiled nodes retained"), Graph->Nodes.Num(), 4);
			TestTrue(TEXT("Flow completeness persisted"), Graph->bIsFlowComplete);
			const auto* Group = Graph->Nodes.FindByPredicate([GroupGuid](const auto& Node) { return Node.NodeGuid == GroupGuid; });
			if (TestNotNull(TEXT("Group persisted"), Group))
			{
				TestEqual(TEXT("Typed success edge persisted"), Group->Transitions[0].TargetNodeGuid, EndGuid);
				TestEqual(TEXT("Both goals persisted"), Group->Objectives.Num(), 2);
				const auto* Goal = CastChecked<UQuestObjectiveTest>(Group->Objectives[0]);
				TestEqual(TEXT("Objective identity persisted"), Goal->ObjectiveId, ObjectiveId);
				TestEqual(TEXT("Subclass configuration persisted"), Goal->TargetCount, 12);
				TestEqual(TEXT("Nested configuration persisted"), Goal->Settings->Value, 23);
				TestEqual(TEXT("Optional role persisted"), Group->Objectives[1]->Requirement, EQuestObjectiveRequirement::Optional);
			}
			const auto* EndPtr = Source->Nodes.FindByPredicate([EndGuid](const UEdGraphNode* Node) { return Node->NodeGuid == EndGuid; });
			const auto* End = EndPtr ? Cast<UQuestEndGraphNode>(EndPtr->Get()) : nullptr;
			const auto* Migrated = End ? End->GetNodeInfoAs<UQuestEndNodeInfo>() : nullptr;
			if (End) { TestEqual(TEXT("Multiple sources retained after cold load"), End->Pins[0]->LinkedTo.Num(), 2); }
			if (TestNotNull(TEXT("Legacy End payload upgraded"), Migrated))
			{
				TestEqual(TEXT("Legacy Notes retained"), Migrated->Notes.ToString(), FString(TEXT("Persisted note")));
				TestEqual(TEXT("Legacy result defaults to success"), Migrated->Result, EQuestResult::Succeeded);
			}
			FKismetEditorUtilities::CompileBlueprint(Reloaded);
			TestEqual(TEXT("Reloaded editable flow recompiles"), Reloaded->Status, BS_UpToDate);
		}
		Reloaded->ClearFlags(RF_Standalone);
	}
	CollectGarbage(RF_NoFlags);
	IFileManager::Get().Delete(*Filename);
	FPackageName::UnRegisterMountPoint(TEXT("/QuestAuthoringTest/"), Directory + TEXT("/"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQuestGroupCompileTest, "IronicRPG.Quest.Editor.GroupResultsAndInlineSnapshot",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQuestGroupCompileTest::RunTest(const FString&)
{
	FFixture F;
	auto* Group = F.AddGroup(); auto* Success = F.AddEnd(); auto* Failure = F.AddEnd();
	if (!TestNotNull(TEXT("Group created from menu"), Group)) { return false; }
	auto* Info = Group->GetNodeInfoAs<UQuestObjectiveGroupNodeInfo>();
	Info->GroupName = FText::FromString(TEXT("Rescue supplies"));
	auto* Goal = AddObjective(Info); AddObjective(Info, true);
	Failure->GetNodeInfoAs<UQuestEndNodeInfo>()->Result = EQuestResult::Failed;
	const FGuid Id = Goal->ObjectiveId;
	const auto* Schema = F.Graph()->GetSchema();
	TestTrue(TEXT("Enter Group"), Schema->TryCreateConnection(F.Graph()->Nodes[0]->Pins[0], Group->Pins[0]));
	TestTrue(TEXT("Success route"), Schema->TryCreateConnection(Group->FindPin(TEXT("Succeeded")), Success->Pins[0]));
	FRPGNewNodeAction Action(FText(), FText(), FText(), URPGGraphNodeKnot::StaticClass());
	auto* Knot = CastChecked<URPGGraphNodeKnot>(Action.PerformAction(F.Graph(), nullptr, FVector2D(400, 200)));
	TestTrue(TEXT("Failure enters Reroute"), Schema->TryCreateConnection(Group->FindPin(TEXT("Failed")), Knot->GetInputPin()));
	TestTrue(TEXT("Failure exits Reroute"), Schema->TryCreateConnection(Knot->GetOutputPin(), Failure->Pins[0]));
	FKismetEditorUtilities::CompileBlueprint(F.Blueprint.Get());
	TestEqual(TEXT("Complete flow compiles"), F.Blueprint->Status, BS_UpToDate);
	const auto* Graph = F.Blueprint->GeneratedClass->GetDefaultObject<UQuest>()->GetRuntimeGraph();
	if (!TestNotNull(TEXT("Compiled Group graph"), Graph)) { return false; }
	TestTrue(TEXT("Configuration and routes complete"), Graph->bIsFlowComplete);
	TestEqual(TEXT("Reroute excluded"), Graph->Nodes.Num(), 4);
	const auto* Copy = FindCompiled(Graph, Group);
	if (!TestNotNull(TEXT("Group exported"), Copy)) { return false; }
	TestEqual(TEXT("Group label"), Copy->GroupName.ToString(), Info->GroupName.ToString());
	TestEqual(TEXT("Both inline definitions retained"), Copy->Objectives.Num(), 2);
	TestEqual(TEXT("Both result transitions retained"), Copy->Transitions.Num(), 2);
	TestEqual(TEXT("Success semantic"), Copy->Transitions[0].Output, EQuestFlowOutput::Succeeded);
	TestEqual(TEXT("Success target"), Copy->Transitions[0].TargetNodeGuid, Success->NodeGuid);
	TestEqual(TEXT("Failure semantic"), Copy->Transitions[1].Output, EQuestFlowOutput::Failed);
	TestEqual(TEXT("Failure target"), Copy->Transitions[1].TargetNodeGuid, Failure->NodeGuid);
	TestEqual(TEXT("End failure result"), FindCompiled(Graph, Failure)->EndResult, EQuestResult::Failed);
	auto* Cloned = CastChecked<UQuestObjectiveTest>(Copy->Objectives[0]);
	TestTrue(TEXT("Definition independently owned"), Cloned != Goal && Cloned->GetOuter() == Graph);
	TestTrue(TEXT("Nested instanced settings deeply cloned"), Cloned->Settings != Goal->Settings && Cloned->Settings->GetOuter() == Cloned);
	TestEqual(TEXT("Objective identity preserved in snapshot"), Cloned->ObjectiveId, Id);
	Cloned->TargetCount = 91;
	TestEqual(TEXT("Compiled mutation does not change authoring"), Goal->TargetCount, 3);
	FKismetEditorUtilities::CompileBlueprint(F.Blueprint.Get());
	TestEqual(TEXT("Recompile retains authored id"), Goal->ObjectiveId, Id);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQuestGroupClipboardTest, "IronicRPG.Quest.Editor.GroupClipboardAndIdentityUndoRedo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQuestGroupClipboardTest::RunTest(const FString&)
{
	FFixture F; auto* Group = F.AddGroup();
	auto* Info = Group->GetNodeInfoAs<UQuestObjectiveGroupNodeInfo>(); auto* Goal = AddObjective(Info);
	const FGuid Id = Goal->ObjectiveId;
	auto* Editors = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>(); Editors->OpenEditorForAsset(F.Blueprint.Get());
	auto* Editor = static_cast<FQuestAssetEditor*>(Editors->FindEditorForAsset(F.Blueprint.Get(), false));
	auto Widget = Editor->CreateWorkingGraphWidget(); Widget->SetNodeSelection(Group, true);
	UObject* OriginalOuter = Info->GetOuter();
	Editor->CopySelectedNodes();
	TestEqual(TEXT("Copy restores source payload path"), Info->GetOuter(), OriginalOuter);
	Editor->PasteNodesHere(FVector2D(600, 0));
	TestEqual(TEXT("Group paste is one edit"), F.Graph()->Nodes.Num(), 3);
	auto* Copy = CastChecked<UQuestObjectiveGroupGraphNode>(F.Graph()->Nodes.Last());
	auto* CopyInfo = Copy->GetNodeInfoAs<UQuestObjectiveGroupNodeInfo>();
	auto* CopyGoal = CastChecked<UQuestObjectiveTest>(CopyInfo->Objectives[0]);
	const FGuid CopyId = CopyGoal->ObjectiveId;
	TestTrue(TEXT("Payload and objective deeply copied"), CopyInfo != Info && CopyGoal != Goal && CopyGoal->Settings != Goal->Settings);
	TestTrue(TEXT("Copy gets new objective identity"), CopyId.IsValid() && CopyId != Id);
	TestEqual(TEXT("Source identity unchanged"), Goal->ObjectiveId, Id);
	TestEqual(TEXT("Copy owns its objective"), CopyGoal->GetOuter(), static_cast<UObject*>(CopyInfo));
	GEditor->UndoTransaction(); TestEqual(TEXT("One Undo removes pasted Group"), F.Graph()->Nodes.Num(), 2);
	GEditor->RedoTransaction(); TestEqual(TEXT("One Redo restores pasted Group"), F.Graph()->Nodes.Num(), 3);
	TestEqual(TEXT("Redo preserves new objective id"), CopyInfo->Objectives[0]->ObjectiveId, CopyId);
	FKismetEditorUtilities::CompileBlueprint(F.Blueprint.Get());
	TestEqual(TEXT("Copied groups compile without shared ids"), F.Blueprint->Status, BS_UpToDate);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQuestGroupDetailsTest, "IronicRPG.Quest.Editor.InlineDetailsDuplicateReorderAndUndoRedo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQuestGroupDetailsTest::RunTest(const FString&)
{
	FFixture F; auto* Group = F.AddGroup(); auto* Info = Group->GetNodeInfoAs<UQuestObjectiveGroupNodeInfo>();
	auto* Goal = AddObjective(Info); const FGuid Id = Goal->ObjectiveId;
	auto* Editors = GEditor->GetEditorSubsystem<UAssetEditorSubsystem>(); Editors->OpenEditorForAsset(F.Blueprint.Get());
	auto* Editor = static_cast<FQuestAssetEditor*>(Editors->FindEditorForAsset(F.Blueprint.Get(), false));
	auto Widget = Editor->CreateWorkingGraphWidget(); Widget->SetNodeSelection(Group, true);
	auto View = Editor->GetInspector()->GetPropertyView();
	Editor->GetInspector()->Tick(FGeometry(), FPlatformTime::Seconds(), 0.01f); View->Tick(FGeometry(), FPlatformTime::Seconds(), 0.01f);
	auto Probe = MakeShared<FObjectiveDetailsState>();
	View->RegisterInstancedCustomPropertyLayout(UQuestObjectiveGroupNodeInfo::StaticClass(),
		FOnGetDetailCustomizationInstance::CreateLambda([Probe]() { return MakeShared<FObjectiveDetailsProbe>(Probe); }));
	View->ForceRefresh(); View->Tick(FGeometry(), FPlatformTime::Seconds(), 0.01f);
	auto Handle = Probe->Handle;
	if (!TestTrue(TEXT("Inline Objectives visible in real Details"), Handle.IsValid() && Handle->IsValidHandle())) { return false; }
	auto Array = Handle->AsArray();
	TestTrue(TEXT("Actual array duplicate succeeds"), Array->DuplicateItem(0) == FPropertyAccess::Success);
	if (!TestEqual(TEXT("Two objectives"), Info->Objectives.Num(), 2)) { return false; }
	const FGuid DuplicateId = Info->Objectives[1]->ObjectiveId;
	TestTrue(TEXT("Duplicated row has its own instance and id"), Info->Objectives[1] != Goal && DuplicateId != Id);
	TestTrue(TEXT("Duplicate settings independent"), CastChecked<UQuestObjectiveTest>(Info->Objectives[1])->Settings != Goal->Settings);
	GEditor->UndoTransaction(); TestEqual(TEXT("One Undo removes duplicate row"), Info->Objectives.Num(), 1);
	GEditor->RedoTransaction();
	if (!TestEqual(TEXT("One Redo restores duplicate row"), Info->Objectives.Num(), 2)) { return false; }
	TestEqual(TEXT("Redo retains duplicate id"), Info->Objectives[1]->ObjectiveId, DuplicateId);
	View->ForceRefresh(); View->Tick(FGeometry(), FPlatformTime::Seconds(), 0.01f);
	Handle = Probe->Handle; Array = Handle->AsArray();
	{
		// The native Details row owns this transaction and notifications; MoveElementTo itself does not.
		FScopedTransaction Move(NSLOCTEXT("QuestTest", "MoveObjective", "Move Objective"));
		Handle->NotifyPreChange();
		TestTrue(TEXT("Move via Details"), Array->MoveElementTo(1, 0) == FPropertyAccess::Success);
		Handle->NotifyPostChange(EPropertyChangeType::ArrayMove);
		Handle->NotifyFinishedChangingProperties();
	}
	TestEqual(TEXT("Moved goal keeps identity"), Info->Objectives[0]->ObjectiveId, DuplicateId);
	TestEqual(TEXT("Original goal keeps identity"), Info->Objectives[1]->ObjectiveId, Id);
	GEditor->UndoTransaction();
	if (!TestEqual(TEXT("Move Undo preserves both objectives"), Info->Objectives.Num(), 2)) { return false; }
	TestEqual(TEXT("One Undo restores order"), Info->Objectives[0]->ObjectiveId, Id);
	View->ForceRefresh(); View->Tick(FGeometry(), FPlatformTime::Seconds(), 0.01f);
	Array = Probe->Handle->AsArray();
	TestTrue(TEXT("Delete via Details"), Array->DeleteItem(1) == FPropertyAccess::Success);
	TestEqual(TEXT("Objective row removed"), Info->Objectives.Num(), 1);
	GEditor->UndoTransaction();
	if (!TestEqual(TEXT("One Undo restores objective row"), Info->Objectives.Num(), 2)) { return false; }
	TestEqual(TEXT("Restored objective keeps identity"), Info->Objectives[1]->ObjectiveId, DuplicateId);
	View->UnregisterInstancedCustomPropertyLayout(UQuestObjectiveGroupNodeInfo::StaticClass());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQuestFlowRulesTest, "IronicRPG.Quest.Editor.ConnectionRulesAndCorruptGraphValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQuestFlowRulesTest::RunTest(const FString&)
{
	FFixture F; auto* A = F.AddGroup(); auto* B = F.AddGroup(); auto* End = F.AddEnd();
	const auto* Schema = F.Graph()->GetSchema();
	TestTrue(TEXT("First source"), Schema->TryCreateConnection(A->Pins[1], B->Pins[0]));
	TestTrue(TEXT("Second source accepted"), Schema->TryCreateConnection(A->Pins[2], B->Pins[0]));
	TestEqual(TEXT("Both sources retained"), B->Pins[0]->LinkedTo.Num(), 2);
	TestFalse(TEXT("Cycle rejected"), Schema->TryCreateConnection(B->Pins[1], A->Pins[0]));
	TestFalse(TEXT("Self link rejected"), Schema->TryCreateConnection(A->Pins[2], A->Pins[0]));
	TestTrue(TEXT("Output can be redirected"), Schema->TryCreateConnection(A->Pins[1], End->Pins[0]));
	TestEqual(TEXT("Redirect preserves the other source"), B->Pins[0]->LinkedTo.Num(), 1);
	Schema->BreakNodeLinks(*End);
	A->Pins[1]->MakeLinkTo(B->Pins[0]); B->Pins[1]->MakeLinkTo(A->Pins[0]);
	AddExpectedError(TEXT("Quest flow cannot contain cycles"), EAutomationExpectedErrorFlags::Contains, 0);
	FKismetEditorUtilities::CompileBlueprint(F.Blueprint.Get());
	TestEqual(TEXT("Raw links cannot bypass cycle validator"), F.Blueprint->Status, BS_Error);
	B->Pins[1]->BreakAllPinLinks();
	A->Pins[1]->MakeLinkTo(End->Pins[0]);
	AddExpectedError(TEXT("violates the graph fan-out policy"), EAutomationExpectedErrorFlags::Contains, 0);
	FKismetEditorUtilities::CompileBlueprint(F.Blueprint.Get());
	TestEqual(TEXT("Raw links cannot bypass single-output policy"), F.Blueprint->Status, BS_Error);
	FFixture Other; auto* Stage = Other.AddGroup();
	const auto* OtherSchema = Other.Graph()->GetSchema();
	TestFalse(TEXT("Cross-asset link rejected"), OtherSchema->TryCreateConnection(Stage->Pins[1], End->Pins[0]));
	FRPGNewNodeAction Action(FText(), FText(), FText(), URPGGraphNodeKnot::StaticClass());
	auto* K1 = CastChecked<URPGGraphNodeKnot>(Action.PerformAction(Other.Graph(), nullptr, FVector2D(400, 0)));
	auto* K2 = CastChecked<URPGGraphNodeKnot>(Action.PerformAction(Other.Graph(), nullptr, FVector2D(500, 0)));
	TestTrue(TEXT("Group to first Reroute"), OtherSchema->TryCreateConnection(Stage->Pins[1], K1->GetInputPin()));
	TestTrue(TEXT("Reroute chain"), OtherSchema->TryCreateConnection(K1->GetOutputPin(), K2->GetInputPin()));
	TestFalse(TEXT("Reroute cannot hide a cycle"), OtherSchema->TryCreateConnection(K2->GetOutputPin(), Stage->Pins[0]));
	K2->GetOutputPin()->MakeLinkTo(Stage->Pins[0]);
	FKismetEditorUtilities::CompileBlueprint(Other.Blueprint.Get());
	TestEqual(TEXT("Compiler also rejects a cycle through Reroutes"), Other.Blueprint->Status, BS_Error);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQuestDraftTest, "IronicRPG.Quest.Editor.DraftAndInvalidObjectives",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQuestDraftTest::RunTest(const FString&)
{
	FFixture F; auto* Group = F.AddGroup(); auto* End = F.AddEnd();
	F.Graph()->GetSchema()->TryCreateConnection(F.Graph()->Nodes[0]->Pins[0], Group->Pins[0]);
	auto* Info = Group->GetNodeInfoAs<UQuestObjectiveGroupNodeInfo>();
	auto* Goal = AddObjective(Info, true);
	Info->Objectives.Add(nullptr);
	FKismetEditorUtilities::CompileBlueprint(F.Blueprint.Get());
	TestEqual(TEXT("Incomplete draft compiles with warnings"), F.Blueprint->Status, BS_UpToDateWithWarnings);
	const auto* Draft = F.Blueprint->GeneratedClass->GetDefaultObject<UQuest>()->GetRuntimeGraph();
	TestTrue(TEXT("Draft snapshot retained but incomplete"), Draft && !Draft->bIsFlowComplete);
	Info->Objectives.Pop();
	auto* Other = AddObjective(Info); Other->ObjectiveId = Goal->ObjectiveId;
	AddExpectedError(TEXT("Quest Objective id is invalid or duplicated"), EAutomationExpectedErrorFlags::Contains, 0);
	FKismetEditorUtilities::CompileBlueprint(F.Blueprint.Get());
	TestEqual(TEXT("Duplicate id is a structural error"), F.Blueprint->Status, BS_Error);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQuestDefeatEnemyGroupAuthoringTest, "IronicRPG.Quest.Editor.DefeatEnemyGroupAuthoring",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQuestDefeatEnemyGroupAuthoringTest::RunTest(const FString&)
{
	FFixture F;
	auto* Group = F.AddGroup();
	auto* Info = Group->GetNodeInfoAs<UQuestObjectiveGroupNodeInfo>();
	auto* Goal = NewObject<UQuestObjectiveDefeatEnemyGroup>(Info);
	Goal->Completion = EEnemyGroupDefeatRequirement::RequiredCount;
	Goal->RequiredCount = 3;
	Info->Objectives = { Goal };
	TestTrue(TEXT("The native objective is concrete and inline-editable"),
		!Goal->GetClass()->HasAnyClassFlags(CLASS_Abstract) && Goal->GetClass()->HasAnyClassFlags(CLASS_EditInlineNew));
	Goal->EnemyGroupReference = TSoftObjectPtr<AEnemyGroup>(FSoftObjectPath(TEXT("/Game/Tests/Encounter.Encounter:PersistentLevel.BossGroup")));
	FKismetEditorUtilities::CompileBlueprint(F.Blueprint.Get());
	if (!TestEqual(TEXT("Configured native defeat objective compiles"), F.Blueprint->Status, BS_UpToDate)) { return false; }
	const auto* Copy = FindCompiled(F.Blueprint->GeneratedClass->GetDefaultObject<UQuest>()->GetRuntimeGraph(), Group);
	if (!TestNotNull(TEXT("The group is exported"), Copy)) { return false; }
	const auto* Exported = Cast<UQuestObjectiveDefeatEnemyGroup>(Copy->Objectives[0]);
	if (!TestNotNull(TEXT("The actual objective type survives compilation"), Exported)) { return false; }
	TestEqual(TEXT("Required count survives compilation"), Exported->RequiredCount, 3);
	TestEqual(TEXT("The explicit group reference survives compilation"), Exported->EnemyGroupReference.ToSoftObjectPath(), Goal->EnemyGroupReference.ToSoftObjectPath());
	TestTrue(TEXT("The node receives a useful count summary"), Exported->GetDisplayLabel().ToString().Contains(TEXT("3")));
	Goal->RequiredCount = 0;
	AddExpectedError(TEXT("Defeat Enemy Group requires a positive count"), EAutomationExpectedErrorFlags::Contains, 1);
	FCompilerResultsLog Results;
	FKismetEditorUtilities::CompileBlueprint(F.Blueprint.Get(), EBlueprintCompileOptions::None, &Results);
	TestEqual(TEXT("Invalid counts fail at compile time"), F.Blueprint->Status, BS_Error);
	Goal->RequiredCount = 1;
	Goal->EnemyGroupReference.Reset();
	AddExpectedError(TEXT("Defeat Enemy Group requires an Enemy Group Reference"), EAutomationExpectedErrorFlags::Contains, 1);
	FKismetEditorUtilities::CompileBlueprint(F.Blueprint.Get(), EBlueprintCompileOptions::None, &Results);
	TestEqual(TEXT("Missing group references fail at compile time"), F.Blueprint->Status, BS_Error);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQuestBlueprintObjectiveTest, "IronicRPG.Quest.Editor.BlueprintObjectiveSubclassAndInstancing",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQuestBlueprintObjectiveTest::RunTest(const FString&)
{
	FFixture F; auto* Group = F.AddGroup(); auto* Info = Group->GetNodeInfoAs<UQuestObjectiveGroupNodeInfo>();
	const FName Name = MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), TEXT("ObjectiveBP"));
	TStrongObjectPtr<UBlueprint> Type(FKismetEditorUtilities::CreateBlueprint(UQuestObjective::StaticClass(), GetTransientPackage(), Name,
		BPTYPE_Normal, TEXT("QuestObjectiveTest")));
	TestEqual(TEXT("Objective BP compiles independently"), Type->Status, BS_UpToDate);
	TestFalse(TEXT("Concrete Blueprint child of abstract base"), Type->GeneratedClass->HasAnyClassFlags(CLASS_Abstract));
	TestTrue(TEXT("Inline class flags inherited"), Type->GeneratedClass->HasAllClassFlags(CLASS_EditInlineNew | CLASS_DefaultToInstanced));
	auto* First = NewObject<UQuestObjective>(Info, Type->GeneratedClass);
	auto* Second = NewObject<UQuestObjective>(Info, Type->GeneratedClass);
	Info->Objectives = { First, Second };
	First->DisplayName = FText::FromString(TEXT("First configured instance"));
	Second->Requirement = EQuestObjectiveRequirement::Optional;
	TestTrue(TEXT("Same class creates separate identities"), First->ObjectiveId.IsValid() && First->ObjectiveId != Second->ObjectiveId);
	FKismetEditorUtilities::CompileBlueprint(F.Blueprint.Get());
	TestEqual(TEXT("Quest containing BP Objective compiles"), F.Blueprint->Status, BS_UpToDate);
	const auto* Copy = FindCompiled(F.Blueprint->GeneratedClass->GetDefaultObject<UQuest>()->GetRuntimeGraph(), Group);
	if (TestNotNull(TEXT("Blueprint goals exported"), Copy))
	{
		TestEqual(TEXT("Blueprint class preserved"), Copy->Objectives[0]->GetClass(), Type->GeneratedClass.Get());
		TestTrue(TEXT("Instance definitions not shared"), Copy->Objectives[0] != First && Copy->Objectives[1] != Second);
	}
	Type->ClearFlags(RF_Standalone);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQuestObjectiveOverrideContractTest, "IronicRPG.Quest.Editor.ObjectiveBlueprintOverrideContract",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQuestObjectiveOverrideContractTest::RunTest(const FString&)
{
	for (const FName Name : { FName(TEXT("OnActivated")), FName(TEXT("EvaluateObjective")), FName(TEXT("OnDeactivated")) })
	{
		const auto* Function = UQuestObjective::StaticClass()->FindFunctionByName(Name);
		if (TestNotNull(*FString::Printf(TEXT("Objective exposes %s override"), *Name.ToString()), Function))
		{ TestTrue(TEXT("Override is a native Blueprint event"), Function->HasAllFunctionFlags(FUNC_BlueprintEvent | FUNC_Native)); }
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQuestMultipleSourcesTest, "IronicRPG.Quest.Editor.MultipleInputSources",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQuestMultipleSourcesTest::RunTest(const FString&)
{
	FFixture F; auto* Group = F.AddGroup(); auto* End = F.AddEnd();
	AddObjective(Group->GetNodeInfoAs<UQuestObjectiveGroupNodeInfo>());
	const auto* Schema = F.Graph()->GetSchema();
	TestTrue(TEXT("Start enters stage"), Schema->TryCreateConnection(F.Graph()->Nodes[0]->Pins[0], Group->Pins[0]));
	TestTrue(TEXT("Success enters shared End"), Schema->TryCreateConnection(Group->Pins[1], End->Pins[0]));
	{
		FScopedTransaction Connection(NSLOCTEXT("QuestTest", "MergeFlow", "Connect merged flow"));
		Group->Modify(); End->Modify();
		TestTrue(TEXT("Failure may also enter the same input"), Schema->TryCreateConnection(Group->Pins[2], End->Pins[0]));
	}
	GEditor->UndoTransaction(); TestEqual(TEXT("One Undo removes only new source"), End->Pins[0]->LinkedTo.Num(), 1);
	GEditor->RedoTransaction();
	TestEqual(TEXT("Input keeps both sources"), End->Pins[0]->LinkedTo.Num(), 2);
	FKismetEditorUtilities::CompileBlueprint(F.Blueprint.Get());
	TestEqual(TEXT("Convergent graph compiles"), F.Blueprint->Status, BS_UpToDate);
	const auto* Graph = F.Blueprint->GeneratedClass->GetDefaultObject<UQuest>()->GetRuntimeGraph();
	const auto* Stage = FindCompiled(Graph, Group);
	if (TestNotNull(TEXT("Merged stage exported"), Stage))
	{
		TestEqual(TEXT("Both result routes exported"), Stage->Transitions.Num(), 2);
		TestTrue(TEXT("Merged graph remains complete"), Graph->bIsFlowComplete);
	}
	Group->Pins[1]->BreakAllPinLinks(); Group->Pins[2]->BreakAllPinLinks();
	FRPGNewNodeAction Reroute(FText(), FText(), FText(), URPGGraphNodeKnot::StaticClass());
	auto* Knot = CastChecked<URPGGraphNodeKnot>(Reroute.PerformAction(F.Graph(), nullptr, FVector2D(400, 0)));
	TestTrue(TEXT("First source enters Reroute"), Schema->TryCreateConnection(Group->Pins[1], Knot->GetInputPin()));
	TestTrue(TEXT("Second source enters Reroute"), Schema->TryCreateConnection(Group->Pins[2], Knot->GetInputPin()));
	TestTrue(TEXT("Merged Reroute reaches End"), Schema->TryCreateConnection(Knot->GetOutputPin(), End->Pins[0]));
	FKismetEditorUtilities::CompileBlueprint(F.Blueprint.Get());
	TestEqual(TEXT("Convergent Reroute compiles"), F.Blueprint->Status, BS_UpToDate);
	Graph = F.Blueprint->GeneratedClass->GetDefaultObject<UQuest>()->GetRuntimeGraph();
	Stage = FindCompiled(Graph, Group);
	if (TestNotNull(TEXT("Rerouted stage exported"), Stage))
	{ TestEqual(TEXT("Both routes survive Reroute convergence"), Stage->Transitions.Num(), 2); }
	return true;
}
#endif
