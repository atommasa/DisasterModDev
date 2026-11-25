// Copyright Ironic Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "NarrativeAsset.h"
#include "NarrativeEditorUtils.h"
#include "NarrativeGraphSchema.h"
#include "NarrativeSystemComponent.h"
#include "Characters/EnemyGroup.h"
#include "Blueprints/DialogueBlueprintGeneratedClass.h"
#include "Nodes/NarrativeStartGraphNode.h"
#include "Nodes/NarrativeConditionalStartNode.h"
#include "Nodes/NarrativeConditionalStartInfo.h"
#include "Nodes/NarrativeInteractionModeNode.h"
#include "Nodes/NarrativeInteractionModeNodeInfo.h"
#include "Nodes/NarrativeSetCameraNode.h"
#include "Nodes/NarrativeMoveSpeakerNode.h"
#include "Nodes/NarrativeMoveSpeakerNodeInfo.h"
#include "Nodes/NarrativeGrantQuestNode.h"
#include "Nodes/NarrativeGrantQuestNodeInfo.h"
#include "Nodes/NarrativeFadeNode.h"
#include "Nodes/NarrativeShowUINode.h"
#include "Nodes/NarrativeFadeNodeInfo.h"
#include "Nodes/NarrativeSetCameraNodeInfo.h"
#include "Nodes/NarrativeDialogueNode.h"
#include "Nodes/NarrativeNodeKnot.h"
#include "Nodes/NarrativeDialogueNodeInfo.h"
#include "Nodes/NarrativeBranchNode.h"
#include "Nodes/NarrativeBranchNodeInfo.h"
#include "Nodes/NarrativePlayerOptionsNode.h"
#include "K2Node_FunctionResult.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Kismet2/CompilerResultsLog.h"
#include "Logging/TokenizedMessage.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Text/STextBlock.h"
#include "ToolMenu.h"
#include "Editor.h"
#include "ScopedTransaction.h"
#include "IDetailTreeNode.h"
#include "IPropertyRowGenerator.h"
#include "PropertyEditorModule.h"
#include "PropertyHandle.h"
#include "Nodes/NarrativeCutsceneNode.h"
#include "Nodes/NarrativeSetVariablesNode.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"
#include "UObject/UnrealType.h"
#include "Widgets/DialogueTransitionWidget.h"
#include "WidgetBlueprint.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "Blueprint/WidgetTree.h"
#include "Animation/WidgetAnimation.h"
#include "Components/Image.h"
#include "MovieScene.h"
#include "Nodes/NarrativeCutsceneNodeInfo.h"
#include "Narrative/NarrativeSequenceLibrary.h"
#include "LevelSequence.h"
#include "LevelSequenceDirector.h"
#include "K2Node_CallFunction.h"
#include "K2Node_FunctionEntry.h"
#include "EdGraphSchema_K2.h"

namespace NarrativeCompilationTests
{
	FString ReadWidgetText(const TSharedRef<SWidget>& Widget)
	{
		if (!Widget->GetVisibility().IsVisible()) { return FString(); }
		FString Text;
		if (Widget->GetType() == FName(TEXT("STextBlock"))) { Text = StaticCastSharedRef<STextBlock>(Widget)->GetText().ToString() + TEXT("\n"); }
		FChildren* Children = Widget->GetChildren();
		for (int32 Index = 0; Index < Children->Num(); ++Index) { Text += ReadWidgetText(Children->GetChildAt(Index)); }
		return Text;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeGrantQuestAuthoringTest, "IronicRPG.Narrative.Editor.GrantQuestAuthoring",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FNarrativeGrantQuestAuthoringTest::RunTest(const FString&)
{
	const FName Name = MakeUniqueObjectName(GetTransientPackage(), UDialogueBlueprint::StaticClass(), TEXT("DialogueGrantQuestTest"));
	TStrongObjectPtr<UDialogueBlueprint> Blueprint(CastChecked<UDialogueBlueprint>(FKismetEditorUtilities::CreateBlueprint(
		UDialogue::StaticClass(), GetTransientPackage(), Name, BPTYPE_Normal, UDialogueBlueprint::StaticClass(),
		UDialogueBlueprintGeneratedClass::StaticClass(), TEXT("NarrativeGrantQuestAuthoringTest"))));
	UEdGraph* Graph = FBlueprintEditorUtils::CreateNewGraph(Blueprint.Get(), UDialogueBlueprint::DialogueGraphName,
		UEdGraph::StaticClass(), UNarrativeGraphSchema::StaticClass());
	FBlueprintEditorUtils::AddUbergraphPage(Blueprint.Get(), Graph);
	Graph->GetSchema()->CreateDefaultNodesForGraph(*Graph);
	FGraphContextMenuBuilder Menu(Graph);
	Graph->GetSchema()->GetGraphContextActions(Menu);
	TSharedPtr<FNewNodeAction> GrantAction;
	for (int32 Index = 0; Index < Menu.GetNumActions(); ++Index)
	{
		const auto Action = StaticCastSharedPtr<FNewNodeAction>(Menu.GetSchemaAction(Index));
		if (Action->NodeClass == UNarrativeGrantQuestNode::StaticClass()) { GrantAction = Action; break; }
	}
	if (!TestTrue(TEXT("Grant Quest appears in the graph menu"), GrantAction.IsValid())) { return false; }
	TestEqual(TEXT("Grant Quest is a Game Logic node"), GrantAction->GetCategory().ToString(), FString(TEXT("Game Logic Nodes")));
	auto* Node = CastChecked<UNarrativeGrantQuestNode>(GrantAction->PerformAction(Graph, Graph->Nodes[0]->Pins[0], FVector2D::ZeroVector));
	Node->GetNodeInfoAs<UNarrativeGrantQuestNodeInfo>()->QuestId = FRPGId(TEXT("q0000"));
	FKismetEditorUtilities::CompileBlueprint(Blueprint.Get());
	TestEqual(TEXT("Valid Grant Quest compiles"), Blueprint->Status, BS_UpToDate);
	const auto* Compiled = CastChecked<UDialogueBlueprintGeneratedClass>(Blueprint->GeneratedClass)->RuntimeGraph.Get();
	const auto* Connection = Compiled && Compiled->EntryNode ? Compiled->EntryNode->OutputPins[0]->Connection : nullptr;
	if (!TestNotNull(TEXT("Default Start connects to the compiled grant"), Connection)) { return false; }
	const auto* Grant = Cast<UNarrativeGrantQuestNodeInfo>(Connection->Parent->NodeInfo);
	if (!TestNotNull(TEXT("Grant Quest settings are available at runtime"), Grant)) { return false; }
	TestEqual(TEXT("Quest ID survives compilation"), Grant->QuestId.Id, FName(TEXT("q0000")));
	const auto& Outputs = Connection->Parent->OutputPins;
	if (!TestEqual(TEXT("Grant Quest has two outputs"), Outputs.Num(), 2)) { return false; }
	TestEqual(TEXT("First output is Accepted"), Outputs[0]->PinName, FName(TEXT("Accepted")));
	TestEqual(TEXT("Second output is Failed"), Outputs[1]->PinName, FName(TEXT("Failed")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeCompilationTest, "IronicRPG.Narrative.Editor.CompiledClassOwnsExecutableGraph",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeCompilationTest::RunTest(const FString&)
{
	const FName Name = MakeUniqueObjectName(GetTransientPackage(), UDialogueBlueprint::StaticClass(), TEXT("DialogueCompilationTest"));
	TStrongObjectPtr<UDialogueBlueprint> Blueprint(CastChecked<UDialogueBlueprint>(FKismetEditorUtilities::CreateBlueprint(
		UDialogue::StaticClass(), GetTransientPackage(), Name, BPTYPE_Normal, UDialogueBlueprint::StaticClass(),
		UDialogueBlueprintGeneratedClass::StaticClass(), TEXT("NarrativeCompilationTest"))));
	UEdGraph* Source = FBlueprintEditorUtils::CreateNewGraph(Blueprint.Get(), UDialogueBlueprint::DialogueGraphName,
		UEdGraph::StaticClass(), UNarrativeGraphSchema::StaticClass());
	FBlueprintEditorUtils::AddUbergraphPage(Blueprint.Get(), Source);
	Source->GetSchema()->CreateDefaultNodesForGraph(*Source);
	UNarrativeStartGraphNode* Start = CastChecked<UNarrativeStartGraphNode>(Source->Nodes[0]);
	UNarrativeInteractionModeNode* Mode = NewObject<UNarrativeInteractionModeNode>(Source);
	Mode->CreateNewGuid();
	Mode->AllocateDefaultPins();
	Source->AddNode(Mode);
	Mode->GetNodeInfoAs<UNarrativeInteractionModeNodeInfo>()->InteractionMode = EDialogueInteractionMode::Focused;
	const TSharedPtr<SGraphNode> ModeVisual = Mode->CreateVisualWidget();
	if (!TestTrue(TEXT("Mode editor node has a visual widget"), ModeVisual.IsValid())) { return false; }
	TestTrue(TEXT("Mode node shows its Focused target"),
		NarrativeCompilationTests::ReadWidgetText(ModeVisual.ToSharedRef()).Contains(TEXT("Mode: Focused")));
	Mode->GetNodeInfoAs<UNarrativeInteractionModeNodeInfo>()->InteractionMode = EDialogueInteractionMode::FreeMovement;
	TestTrue(TEXT("The same visual immediately shows the new target"),
		NarrativeCompilationTests::ReadWidgetText(ModeVisual.ToSharedRef()).Contains(TEXT("Mode: Free Movement")));
	TestTrue(TEXT("Free movement explains its presentation"),
		NarrativeCompilationTests::ReadWidgetText(ModeVisual.ToSharedRef()).Contains(TEXT("gameplay controls")));
	Mode->GetNodeInfoAs<UNarrativeInteractionModeNodeInfo>()->InteractionMode = EDialogueInteractionMode::Focused;
	TestFalse(TEXT("Returning to Focused removes the old mode label"),
		NarrativeCompilationTests::ReadWidgetText(ModeVisual.ToSharedRef()).Contains(TEXT("Free Movement")));
	FGraphContextMenuBuilder Menu(Source);
	Source->GetSchema()->GetGraphContextActions(Menu);
	int32 ModeActions = 0;
	for (int32 Index = 0; Index < Menu.GetNumActions(); ++Index)
	{
		const auto Action = StaticCastSharedPtr<FNewNodeAction>(Menu.GetSchemaAction(Index));
		if (Action->NodeClass == UNarrativeInteractionModeNode::StaticClass())
		{
			++ModeActions;
			TestEqual(TEXT("Mode action belongs to Presentation Nodes"), Action->GetCategory().ToString(), FString(TEXT("Presentation Nodes")));
		}
	}
	TestEqual(TEXT("Mode has a single context action"), ModeActions, 1);
	UNarrativeDialogueNode* Line = NewObject<UNarrativeDialogueNode>(Source);
	Line->CreateNewGuid();
	Line->AllocateDefaultPins();
	Source->AddNode(Line);
	Line->GetNodeInfoAs<UNarrativeDialogueNodeInfo>()->DialogueLine.DialogueText = FText::FromString(TEXT("compiled"));
	Line->GetNodeInfoAs<UNarrativeDialogueNodeInfo>()->CameraShot.Mode = EDialogueCameraMode::Actor;
	Line->GetNodeInfoAs<UNarrativeDialogueNodeInfo>()->CameraShot.Target = EDialogueCameraTarget::Player;
	Line->GetNodeInfoAs<UNarrativeDialogueNodeInfo>()->CameraShot.CameraOffset = FVector(220, 40, 30);
	UNarrativeNodeKnot* Knot = NewObject<UNarrativeNodeKnot>(Source);
	Knot->CreateNewGuid();
	Knot->AllocateDefaultPins();
	Source->AddNode(Knot);
	Start->Pins[0]->MakeLinkTo(Mode->Pins[0]);
	Mode->Pins[1]->MakeLinkTo(Knot->GetInputPin());
	Knot->GetOutputPin()->MakeLinkTo(Line->Pins[0]);
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint.Get());
	Blueprint->GeneratedClass->GetDefaultObject<UDialogue>()->bAllowReplay = true;
	FKismetEditorUtilities::CompileBlueprint(Blueprint.Get());
	TestEqual(TEXT("Blueprint compiled"), Blueprint->Status, BS_UpToDate);
	auto* Class = Cast<UDialogueBlueprintGeneratedClass>(Blueprint->GeneratedClass);
	if (!TestNotNull(TEXT("Generated class"), Class) || !TestNotNull(TEXT("Cook-visible graph"), Class->RuntimeGraph.Get()))
	{
		return false;
	}
	TestTrue(TEXT("Graph owned by generated class"), Class->RuntimeGraph->GetOuter() == Class);
	TestEqual(TEXT("Reroute excluded from executable nodes"), Class->RuntimeGraph->Nodes.Num(), 3);
	TestEqual(TEXT("Entry stable id"), Class->RuntimeGraph->EntryNode->NodeGuid, Start->NodeGuid);
	TestEqual(TEXT("Compiled mode precedes reroute and dialogue"), Class->RuntimeGraph->EntryNode->OutputPins[0]->Connection->Parent->NodeGuid, Mode->NodeGuid);
	TStrongObjectPtr<UNarrativeSystemComponent> Component(NewObject<UNarrativeSystemComponent>());
	TestTrue(TEXT("Play using only generated class"), Component->BeginDialogue(Class));
	TestEqual(TEXT("Compiled content"), Component->GetCurrentLine().DialogueText.ToString(), FString(TEXT("compiled")));
	const auto* CompiledLine = CastChecked<UNarrativeDialogueNodeInfo>(Component->GetCurrentNodeInfo());
	TestEqual(TEXT("Compiled graph preserves camera mode"), CompiledLine->CameraShot.Mode, EDialogueCameraMode::Actor);
	TestEqual(TEXT("Compiled graph preserves camera target"), CompiledLine->CameraShot.Target, EDialogueCameraTarget::Player);
	TestEqual(TEXT("Compiled graph preserves framing parameters"), CompiledLine->CameraShot.CameraOffset, FVector(220, 40, 30));
	Component->StopDialogue();
	Line->GetNodeInfoAs<UNarrativeDialogueNodeInfo>()->DialogueLine.DialogueText = FText::FromString(TEXT("recompiled"));
	FKismetEditorUtilities::CompileBlueprint(Blueprint.Get());
	TestTrue(TEXT("Play after compilation without asset editor or save"), Component->BeginDialogue(Blueprint->GeneratedClass.Get()));
	TestEqual(TEXT("Fresh compiled content"), Component->GetCurrentLine().DialogueText.ToString(), FString(TEXT("recompiled")));
	Component->StopDialogue();
	UNarrativeBranchNode* Branch = NewObject<UNarrativeBranchNode>(Source);
	Branch->CreateNewGuid();
	Branch->AllocateDefaultPins();
	Source->AddNode(Branch);
	Branch->GetNodeInfoAs<UNarrativeBranchNodeInfo>()->ImplementationType = EConditionImplementationType::CIT_ConditionFunction;
	UNarrativePlayerOptionsNode* Options = NewObject<UNarrativePlayerOptionsNode>(Source);
	Options->CreateNewGuid();
	Options->AllocateDefaultPins();
	Source->AddNode(Options);
	Start->Pins[0]->BreakAllPinLinks();
	Mode->Pins[1]->BreakAllPinLinks();
	Start->Pins[0]->MakeLinkTo(Branch->Pins[0]);
	Branch->Pins[1]->MakeLinkTo(Options->Pins[0]);
	Options->Pins[1]->MakeLinkTo(Line->Pins[0]);
	// Remove the now-unused reroute to keep every connected chain executable.
	Knot->GetOutputPin()->BreakAllPinLinks();
	for (UNarrativeGraphNodeBase* Node :
		{ static_cast<UNarrativeGraphNodeBase*>(Branch), static_cast<UNarrativeGraphNodeBase*>(Options) })
	{
		UEdGraph* Function = FNarrativeEditorUtils::GetOrCreateFunctionGraph(Blueprint.Get(), Node->CreateCallableBindingName(), Node->GetFunctionAsSignature());
		for (UEdGraphNode* FunctionNode : Function->Nodes)
		{
			if (UK2Node_FunctionResult* Result = Cast<UK2Node_FunctionResult>(FunctionNode))
			{
				Result->FindPinChecked(TEXT("ReturnValue"))->DefaultValue = TEXT("true");
			}
		}
	}
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint.Get());
	FKismetEditorUtilities::CompileBlueprint(Blueprint.Get());
	TestEqual(TEXT("Authored predicates compiled"), Blueprint->Status, BS_UpToDate);
	TestTrue(TEXT("Branch invokes authored BP predicate"), Component->BeginDialogue(Blueprint->GeneratedClass.Get()));
	TestEqual(TEXT("Authored option predicate produces an option"), Component->GetCurrentOptions().Num(), 1);
	if (Component->GetCurrentOptions().Num() == 1)
	{
		TestTrue(TEXT("Option predicate revalidated through reflection"), Component->SelectOption(Component->GetCurrentOptions()[0].OptionGuid));
		TestEqual(TEXT("Option edge reaches dialogue"), Component->GetCurrentLine().DialogueText.ToString(), FString(TEXT("recompiled")));
	}
	Component->StopDialogue();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeSpeakerIdentityTest, "IronicRPG.Narrative.Editor.SpeakerIdentityCompilation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeSpeakerIdentityTest::RunTest(const FString&)
{
	const FName Name = MakeUniqueObjectName(GetTransientPackage(), UDialogueBlueprint::StaticClass(), TEXT("SpeakerIdentityTest"));
	TStrongObjectPtr<UDialogueBlueprint> Blueprint(CastChecked<UDialogueBlueprint>(FKismetEditorUtilities::CreateBlueprint(
		UDialogue::StaticClass(), GetTransientPackage(), Name, BPTYPE_Normal, UDialogueBlueprint::StaticClass(),
		UDialogueBlueprintGeneratedClass::StaticClass(), TEXT("SpeakerIdentityTest"))));
	UEdGraph* Graph = FBlueprintEditorUtils::CreateNewGraph(Blueprint.Get(), UDialogueBlueprint::DialogueGraphName,
		UEdGraph::StaticClass(), UNarrativeGraphSchema::StaticClass());
	FBlueprintEditorUtils::AddUbergraphPage(Blueprint.Get(), Graph);
	Graph->GetSchema()->CreateDefaultNodesForGraph(*Graph);
	auto* Start = CastChecked<UNarrativeStartGraphNode>(Graph->Nodes[0]);
	auto* Line = NewObject<UNarrativeDialogueNode>(Graph);
	Line->CreateNewGuid();
	Line->AllocateDefaultPins();
	Graph->AddNode(Line);
	Start->Pins[0]->MakeLinkTo(Line->Pins[0]);
	auto* Info = Line->GetNodeInfoAs<UNarrativeDialogueNodeInfo>();
	Info->DialogueLine.DialogueText = FText::FromString(TEXT("identity"));
	Info->SpeakerName = FText::FromString(TEXT("Guide"));
	FSpeakerData Guide;
	Guide.SpeakerSource = ESpeakerSource::LiteralName;
	Guide.SpeakerName = Info->SpeakerName;
	Blueprint->GeneratedClass->GetDefaultObject<UDialogue>()->Speakers = { Guide };
	Blueprint->GeneratedClass->GetDefaultObject<UDialogue>()->bAllowReplay = true;
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint.Get());
	FKismetEditorUtilities::CompileBlueprint(Blueprint.Get());
	TestEqual(TEXT("Legacy speaker compiles"), Blueprint->Status, BS_UpToDate);
	UDialogue* Definition = Blueprint->GeneratedClass->GetDefaultObject<UDialogue>();
	const FGuid Id = Definition->Speakers[0].SpeakerGuid;
	TestTrue(TEXT("Legacy definition receives identity during compile"), Id.IsValid());
	TestEqual(TEXT("Unique legacy name migrates source node"), Info->SpeakerGuid, Id);
	TStrongObjectPtr<UNarrativeSystemComponent> Component(NewObject<UNarrativeSystemComponent>());
	TestTrue(TEXT("Compiled identity is playable"), Component->BeginDialogue(Blueprint->GeneratedClass.Get()));
	TestEqual(TEXT("Runtime graph preserves source speaker identity"), Component->GetCurrentSpeakerGuid(), Id);
	Component->StopDialogue();
	Definition->Speakers[0].SpeakerName = FText::FromString(TEXT("Renamed guide"));
	FKismetEditorUtilities::CompileBlueprint(Blueprint.Get());
	TestEqual(TEXT("Rename preserves identity"), Info->SpeakerGuid, Id);
	TestEqual(TEXT("Compile refreshes fallback display name"), Info->SpeakerName.ToString(), FString(TEXT("Renamed guide")));
	TestTrue(TEXT("Node title resolves current identity"), Line->GetNodeTitle(ENodeTitleType::EditableTitle).ToString().Contains(TEXT("Renamed guide")));
	Definition = Blueprint->GeneratedClass->GetDefaultObject<UDialogue>();
	Guide.SpeakerName = FText::FromString(TEXT("Same name"));
	Guide.SpeakerGuid = FGuid::NewGuid();
	FSpeakerData Other = Guide;
	Other.SpeakerGuid = FGuid::NewGuid();
	Definition->Speakers = { Guide, Other };
	Info->SpeakerGuid.Invalidate();
	Info->SpeakerName = Guide.SpeakerName;
	FKismetEditorUtilities::CompileBlueprint(Blueprint.Get());
	TestFalse(TEXT("Ambiguous legacy names remain unresolved"), Info->SpeakerGuid.IsValid());
	TestTrue(TEXT("Ambiguous legacy titles still explain their unresolved identity"),
		Line->GetNodeTitle(ENodeTitleType::EditableTitle).ToString().Contains(TEXT("Unresolved Speaker")));
	TestEqual(TEXT("Unresolved legacy display text is preserved"), Info->SpeakerName.ToString(), FString(TEXT("Same name")));
	TestTrue(TEXT("Author can explicitly choose a same-name speaker"), Line->SetSpeaker(Other.SpeakerGuid));
	FKismetEditorUtilities::CompileBlueprint(Blueprint.Get());
	TestEqual(TEXT("Explicit selection survives compilation"), Info->SpeakerGuid, Other.SpeakerGuid);
	Definition = Blueprint->GeneratedClass->GetDefaultObject<UDialogue>();
	Definition->Speakers.RemoveAt(1);
	FKismetEditorUtilities::CompileBlueprint(Blueprint.Get());
	TestEqual(TEXT("Removed identity cannot silently bind the remaining same-name role"), Info->SpeakerGuid, Other.SpeakerGuid);
	TestTrue(TEXT("A deleted speaker still produces a missing-speaker warning"),
		Line->GetNodeTitle(ENodeTitleType::EditableTitle).ToString().Contains(TEXT("Missing Speaker")));
	TestTrue(TEXT("Author can clear speaker"), Line->SetSpeaker(FGuid()));
	TestFalse(TEXT("Clear removes identity"), Info->SpeakerGuid.IsValid());
	TestTrue(TEXT("Clear removes legacy display name"), Info->SpeakerName.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeSpeakerCreationTest, "IronicRPG.Narrative.Editor.SpeakerIdentityAtCreation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeSpeakerCreationTest::RunTest(const FString&)
{
	const FName Name = MakeUniqueObjectName(GetTransientPackage(), UDialogueBlueprint::StaticClass(), TEXT("SpeakerCreation"));
	TStrongObjectPtr<UDialogueBlueprint> Blueprint(CastChecked<UDialogueBlueprint>(FKismetEditorUtilities::CreateBlueprint(
		UDialogue::StaticClass(), GetTransientPackage(), Name, BPTYPE_Normal, UDialogueBlueprint::StaticClass(),
		UDialogueBlueprintGeneratedClass::StaticClass(), TEXT("SpeakerCreation"))));
	UEdGraph* Graph = FBlueprintEditorUtils::CreateNewGraph(Blueprint.Get(), UDialogueBlueprint::DialogueGraphName,
		UEdGraph::StaticClass(), UNarrativeGraphSchema::StaticClass());
	FBlueprintEditorUtils::AddUbergraphPage(Blueprint.Get(), Graph);
	Graph->GetSchema()->CreateDefaultNodesForGraph(*Graph);
	UDialogue* Definition = Blueprint->GeneratedClass->GetDefaultObject<UDialogue>();
	FSpeakerData Speaker;
	Speaker.SpeakerSource = ESpeakerSource::LiteralName;
	Speaker.SpeakerName = FText::FromString(TEXT("Guide"));
	Speaker.SpeakerGuid = FGuid::NewGuid();
	FSpeakerData SameName = Speaker;
	SameName.SpeakerGuid = FGuid::NewGuid();
	Definition->Speakers = { Speaker, SameName };
	TArray<FGuid> CreatedIds;
	for (int32 Pass = 0; Pass < 2; ++Pass)
	{
		if (Pass == 1) { Definition->Speakers[0].SpeakerGuid.Invalidate(); }
		FGraphContextMenuBuilder Menu(Graph);
		Graph->GetSchema()->GetGraphContextActions(Menu);
		int32 Created = 0;
		for (int32 Index = 0; Index < Menu.GetNumActions(); ++Index)
		{
			const auto Action = StaticCastSharedPtr<FNewNodeAction>(Menu.GetSchemaAction(Index));
			if (Action->NodeClass != UNarrativeDialogueNode::StaticClass() ||
				(!Action->SpeakerData.SpeakerGuid.IsValid() && Action->SpeakerData.SpeakerName.IsEmpty())) { continue; }
			const FGuid ExpectedId = Action->SpeakerData.SpeakerGuid;
			TestTrue(TEXT("Every speaker creation entry has a valid identity"), ExpectedId.IsValid());
			auto* Line = CastChecked<UNarrativeDialogueNode>(Action->PerformAction(Graph, nullptr, FVector2D(Index * 200, Pass * 200)));
			auto* Info = Line->GetNodeInfoAs<UNarrativeDialogueNodeInfo>();
			TestEqual(TEXT("Creating from the menu immediately stores the selected speaker identity"), Info->SpeakerGuid, ExpectedId);
			TestEqual(TEXT("Creation keeps the selected display name"), Info->SpeakerName.ToString(), FString(TEXT("Guide")));
			const auto Visual = Line->CreateVisualWidget();
			const FString VisualText = NarrativeCompilationTests::ReadWidgetText(Visual.ToSharedRef());
			TestTrue(TEXT("The new visual shows the selected speaker name"), VisualText.Contains(TEXT("Guide")));
			TestFalse(TEXT("A new speaker node is resolved before compilation"),
				VisualText.Contains(TEXT("Unresolved Speaker")));
			TestFalse(TEXT("A new speaker node does not refer to a missing definition"),
				Line->GetNodeTitle(ENodeTitleType::EditableTitle).ToString().Contains(TEXT("Missing Speaker")));
			GEditor->UndoTransaction();
			TestFalse(TEXT("One Undo removes the new speaker node"), Graph->Nodes.Contains(Line));
			Visual->UpdateGraphNode();
			GEditor->RedoTransaction();
			TestEqual(TEXT("Redo restores the selected speaker identity"), Line->GetNodeInfoAs<UNarrativeDialogueNodeInfo>()->SpeakerGuid, ExpectedId);
			CreatedIds.Add(Line->GetNodeInfoAs<UNarrativeDialogueNodeInfo>()->SpeakerGuid);
			++Created;
		}
		TestEqual(TEXT("Same-name speakers retain separate creation entries"), Created, 2);
	}
	if (!TestEqual(TEXT("Both menu passes created all speaker choices"), CreatedIds.Num(), 4)) { return false; }
	TestTrue(TEXT("Same-name menu choices preserve distinct identities"), CreatedIds[0] != CreatedIds[1]);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativePreviewAuthoringTest, "IronicRPG.Narrative.Editor.NodePreviewAuthoring",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativePreviewAuthoringTest::RunTest(const FString&)
{
	const FName Name = MakeUniqueObjectName(GetTransientPackage(), UDialogueBlueprint::StaticClass(), TEXT("PreviewAuthoring"));
	TStrongObjectPtr<UDialogueBlueprint> BP(CastChecked<UDialogueBlueprint>(FKismetEditorUtilities::CreateBlueprint(
		UDialogue::StaticClass(), GetTransientPackage(), Name, BPTYPE_Normal, UDialogueBlueprint::StaticClass(),
		UDialogueBlueprintGeneratedClass::StaticClass(), TEXT("PreviewAuthoring"))));
	UEdGraph* Graph = FBlueprintEditorUtils::CreateNewGraph(BP.Get(), UDialogueBlueprint::DialogueGraphName,
		UEdGraph::StaticClass(), UNarrativeGraphSchema::StaticClass());
	FBlueprintEditorUtils::AddUbergraphPage(BP.Get(), Graph);
	Graph->GetSchema()->CreateDefaultNodesForGraph(*Graph);
	auto* Start = CastChecked<UNarrativeStartGraphNode>(Graph->Nodes[0]);
	auto Add = [Graph](UClass* Class)
	{
		auto* Node = NewObject<UEdGraphNode>(Graph, Class, NAME_None, RF_Transactional);
		Node->CreateNewGuid();
		Node->AllocateDefaultPins();
		Graph->AddNode(Node);
		return Node;
	};
	auto* Branch = CastChecked<UNarrativeBranchNode>(Add(UNarrativeBranchNode::StaticClass()));
	auto* BranchInfo = Branch->GetNodeInfoAs<UNarrativeBranchNodeInfo>();
	BranchInfo->ImplementationType = EConditionImplementationType::CIT_ConditionFunction;
	auto* Options = CastChecked<UNarrativePlayerOptionsNode>(Add(UNarrativePlayerOptionsNode::StaticClass()));
	auto* OptionsInfo = Options->GetNodeInfoAs<UNarrativePlayerOptionsNodeInfo>();
	OptionsInfo->Options.AddDefaulted();
	Options->SyncPin();
	auto* First = CastChecked<UNarrativeDialogueNode>(Add(UNarrativeDialogueNode::StaticClass()));
	auto* Second = CastChecked<UNarrativeDialogueNode>(Add(UNarrativeDialogueNode::StaticClass()));
	First->GetNodeInfoAs<UNarrativeDialogueNodeInfo>()->DialogueLine.DialogueText = FText::FromString(TEXT("first"));
	Second->GetNodeInfoAs<UNarrativeDialogueNodeInfo>()->DialogueLine.DialogueText = FText::FromString(TEXT("second"));
	auto* Knot = CastChecked<UNarrativeNodeKnot>(Add(UNarrativeNodeKnot::StaticClass()));
	Start->Pins[0]->MakeLinkTo(Branch->Pins[0]);
	Branch->Pins[1]->MakeLinkTo(Knot->GetInputPin());
	Knot->GetOutputPin()->MakeLinkTo(Options->Pins[0]);
	Branch->Pins[2]->MakeLinkTo(Second->Pins[0]);
	Options->Pins[1]->MakeLinkTo(First->Pins[0]);
	Options->Pins[2]->MakeLinkTo(Second->Pins[0]);

	const FProperty* Enabled = FindFProperty<FBoolProperty>(UNarrativeNodeInfo::StaticClass(), TEXT("bEnabledInEditor"));
	const FProperty* Result = FindFProperty<FEnumProperty>(UNarrativeBranchNodeInfo::StaticClass(), TEXT("EditorResultOverride"));
	TestTrue(TEXT("Enabled is editable and stripped from cooked data"), Enabled && Enabled->HasAllPropertyFlags(CPF_Edit | CPF_EditorOnly));
	TestTrue(TEXT("Branch override is editable and stripped from cooked data"), Result && Result->HasAllPropertyFlags(CPF_Edit | CPF_EditorOnly));
	TStrongObjectPtr<UToolMenu> Menu(NewObject<UToolMenu>());
	Branch->GetNodeContextMenuActions(Menu.Get(), nullptr);
	FToolMenuEntry* Entry = Menu->FindSection("NarrativePreview")->FindEntry("NarrativeEnabled");
	if (!TestNotNull(TEXT("Every narrative node has an enabled menu action"), Entry)) { return false; }
	FToolMenuEntry* Toggle = Entry;
	if (!TestNotNull(TEXT("Toggle is executable"), Toggle)) { return false; }
	TestTrue(TEXT("New nodes are enabled"), BranchInfo->bEnabledInEditor);
	const auto Visual = Branch->CreateVisualWidget();
	Toggle->TryExecuteToolUIAction(FToolMenuContext());
	TestFalse(TEXT("Menu changes the same NodeInfo edited by Details"), BranchInfo->bEnabledInEditor);
	TestTrue(TEXT("Disabled node has a visible marker"), NarrativeCompilationTests::ReadWidgetText(Visual.ToSharedRef()).Contains(TEXT("DISABLED")));
	TestFalse(TEXT("Disabled marker omits output routing details"),
		FNarrativeEditorUtils::GetNodePreviewStatus(BranchInfo).ToString().Contains(TEXT("Output 0")));
	GEditor->UndoTransaction();
	TestTrue(TEXT("Undo restores enabled"), BranchInfo->bEnabledInEditor);
	GEditor->RedoTransaction();
	TestFalse(TEXT("Redo restores disabled"), BranchInfo->bEnabledInEditor);
	Toggle->TryExecuteToolUIAction(FToolMenuContext());

	auto* ForceTrue = Menu->FindSection("NarrativePreview")->FindEntry("NarrativeBranchPreview1");
	auto* ForceFalse = Menu->FindSection("NarrativePreview")->FindEntry("NarrativeBranchPreview2");
	ForceTrue->TryExecuteToolUIAction(FToolMenuContext());
	TestEqual(TEXT("Force menu stores the branch override"), BranchInfo->EditorResultOverride, ENarrativeBranchPreviewResult::ForceTrue);
	TestTrue(TEXT("Forced branch has a visible marker"),
		NarrativeCompilationTests::ReadWidgetText(Visual.ToSharedRef()).Contains(TEXT("FORCE TRUE")));
	TStrongObjectPtr<UToolMenu> ReadOnlyMenu(NewObject<UToolMenu>());
	FNarrativeEditorUtils::AddNodePreviewMenu(ReadOnlyMenu.Get(), Branch, true);
	TestFalse(TEXT("Debug/read-only menu cannot edit"),
		ReadOnlyMenu->FindSection("NarrativePreview")->FindEntry("NarrativeEnabled")->TryExecuteToolUIAction(FToolMenuContext()));

	TStrongObjectPtr<UToolMenu> OptionsMenu(NewObject<UToolMenu>());
	Options->GetNodeContextMenuActions(OptionsMenu.Get(), nullptr);
	OptionsMenu->FindSection("NarrativePreview")->FindEntry("NarrativeEnabled")->TryExecuteToolUIAction(FToolMenuContext());
	TestFalse(TEXT("Options still supports disabling"), OptionsInfo->bEnabledInEditor);
	for (UEdGraphNode* Node : { static_cast<UEdGraphNode*>(Start), static_cast<UEdGraphNode*>(Knot) })
	{
		auto* Info = FNarrativeEditorUtils::GetNodeInfo(Node);
		if (!TestNotNull(TEXT("Routing nodes retain their legacy payload"), Info)) { return false; }
		TestFalse(TEXT("Structural routing nodes cannot be disabled"), FNarrativeEditorUtils::CanDisableNode(Node));
		Info->bEnabledInEditor = false;
		TStrongObjectPtr<UToolMenu> NodeMenu(NewObject<UToolMenu>());
		Node->GetNodeContextMenuActions(NodeMenu.Get(), nullptr);
		TestNull(TEXT("Routing nodes have no preview menu"), NodeMenu->FindSection("NarrativePreview"));
		TestTrue(TEXT("Legacy disabled routing payloads have no status"), FNarrativeEditorUtils::GetNodePreviewStatus(Info).IsEmpty());
		TestFalse(TEXT("Routing nodes do not show a disabled marker"),
			NarrativeCompilationTests::ReadWidgetText(Node->CreateVisualWidget().ToSharedRef()).Contains(TEXT("DISABLED")));
	}

	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(BP.Get());
	BP->GeneratedClass->GetDefaultObject<UDialogue>()->bAllowReplay = true;
	FKismetEditorUtilities::CompileBlueprint(BP.Get());
	TestEqual(TEXT("Debug controls compile without generating missing predicates"), BP->Status, BS_UpToDate);
	const auto* Class = CastChecked<UDialogueBlueprintGeneratedClass>(BP->GeneratedClass);
	TestTrue(TEXT("Compilation ignores a legacy disabled Start payload"), Class->RuntimeGraph->EntryNode->NodeInfo->bEnabledInEditor);
	TestEqual(TEXT("Reroute remains excluded from executable graph"), Class->RuntimeGraph->Nodes.Num(), 5);
	TStrongObjectPtr<UNarrativeSystemComponent> Component(NewObject<UNarrativeSystemComponent>());
	TestTrue(TEXT("Compiled preview graph plays"), Component->BeginDialogue(BP->GeneratedClass.Get()));
	TestEqual(TEXT("Forced true then disabled options reaches output zero"),
		Component->GetCurrentLine().DialogueText.ToString(), FString(TEXT("first")));
	Component->StopDialogue();
	ForceFalse->TryExecuteToolUIAction(FToolMenuContext());
	FKismetEditorUtilities::CompileBlueprint(BP.Get());
	TestTrue(TEXT("Recompiled override plays"), Component->BeginDialogue(BP->GeneratedClass.Get()));
	TestEqual(TEXT("Forced false uses the second output"), Component->GetCurrentLine().DialogueText.ToString(), FString(TEXT("second")));
	Component->StopDialogue();

	// Exercise the same editor-only property filter used by cooked object serialization.
	BranchInfo->bEnabledInEditor = false;
	TArray<uint8> Bytes;
	FMemoryWriter Writer(Bytes);
	FObjectAndNameAsStringProxyArchive Save(Writer, false);
	Save.SetFilterEditorOnly(true);
	BranchInfo->Serialize(Save);
	TStrongObjectPtr<UNarrativeBranchNodeInfo> CookedInfo(NewObject<UNarrativeBranchNodeInfo>());
	FMemoryReader Reader(Bytes);
	FObjectAndNameAsStringProxyArchive Load(Reader, true);
	Load.SetFilterEditorOnly(true);
	CookedInfo->Serialize(Load);
	TestTrue(TEXT("Cook filtering discards disabled preview"), CookedInfo->bEnabledInEditor);
	TestEqual(TEXT("Cook filtering discards forced branch result"), CookedInfo->EditorResultOverride, ENarrativeBranchPreviewResult::UseCondition);
	TestEqual(TEXT("Cook filtering preserves real condition mode"), CookedInfo->ImplementationType, BranchInfo->ImplementationType);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeNodeCreationUndoTest, "IronicRPG.Narrative.Editor.NodeCreationUndoRedo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeNodeCreationUndoTest::RunTest(const FString&)
{
	const FName Name = MakeUniqueObjectName(GetTransientPackage(), UDialogueBlueprint::StaticClass(), TEXT("NodeCreationUndo"));
	TStrongObjectPtr<UDialogueBlueprint> BP(CastChecked<UDialogueBlueprint>(FKismetEditorUtilities::CreateBlueprint(
		UDialogue::StaticClass(), GetTransientPackage(), Name, BPTYPE_Normal, UDialogueBlueprint::StaticClass(),
		UDialogueBlueprintGeneratedClass::StaticClass(), TEXT("NodeCreationUndo"))));
	UEdGraph* Graph = FBlueprintEditorUtils::CreateNewGraph(BP.Get(), UDialogueBlueprint::DialogueGraphName,
		UEdGraph::StaticClass(), UNarrativeGraphSchema::StaticClass());
	FBlueprintEditorUtils::AddUbergraphPage(BP.Get(), Graph);
	Graph->SetFlags(RF_Transactional);
	for (UClass* Class : { UNarrativeDialogueNode::StaticClass(), UNarrativeBranchNode::StaticClass(),
		UNarrativePlayerOptionsNode::StaticClass(), UNarrativeSetVariablesNode::StaticClass(), UNarrativeCutsceneNode::StaticClass(),
		UNarrativeInteractionModeNode::StaticClass(), UNarrativeSetCameraNode::StaticClass(), UNarrativeNodeKnot::StaticClass(),
		UNarrativeFadeOutNode::StaticClass(), UNarrativeFadeInNode::StaticClass(), UNarrativeShowUINode::StaticClass() })
	{
		FNewNodeAction Action(FText(), FText::FromString(Class->GetName()), FText(), Class);
		UEdGraphNode* Node = Action.PerformAction(Graph, nullptr, FVector2D::ZeroVector);
		if (!TestNotNull(TEXT("The real create action returns a node"), Node)) { return false; }
		TStrongObjectPtr<UNarrativeNodeInfo> Info(FNarrativeEditorUtils::GetNodeInfo(Node));
		if (!TestNotNull(TEXT("Created node has its payload"), Info.Get())) { return false; }
		// Slate can retain the visual until the graph processes its next refresh after Undo.
		const TSharedPtr<SGraphNode> Visual = Node->CreateVisualWidget();
		TestTrue(TEXT("The action creates a visible node"), Graph->Nodes.Contains(Node) && Visual.IsValid());
		GEditor->UndoTransaction();
		TestFalse(TEXT("Undo removes the new node"), Graph->Nodes.Contains(Node));
		TestNull(TEXT("Undo clears the removed node payload"), FNarrativeEditorUtils::GetNodeInfo(Node));
		Visual->UpdateGraphNode();
		GEditor->RedoTransaction();
		TestTrue(TEXT("Redo restores the new node"), Graph->Nodes.Contains(Node));
		TestTrue(TEXT("Redo restores its original payload"), FNarrativeEditorUtils::GetNodeInfo(Node) == Info.Get());
		Visual->UpdateGraphNode();

		TStrongObjectPtr<UToolMenu> Menu(NewObject<UToolMenu>());
		Node->GetNodeContextMenuActions(Menu.Get(), nullptr);
		if (Node->IsA<UNarrativeNodeKnot>())
		{
			TestNull(TEXT("Reroute has no disable menu after Redo"), Menu->FindSection("NarrativePreview"));
			TestFalse(TEXT("Reroute has no disabled badge"),
				NarrativeCompilationTests::ReadWidgetText(Visual.ToSharedRef()).Contains(TEXT("DISABLED")));
		}
		else
		{
			Menu->FindSection("NarrativePreview")->FindEntry("NarrativeEnabled")->TryExecuteToolUIAction(FToolMenuContext());
			TestTrue(TEXT("Executable nodes, including the custom Dialogue title, show their disabled marker"),
				NarrativeCompilationTests::ReadWidgetText(Visual.ToSharedRef()).Contains(TEXT("DISABLED")));
		}
		{
			const FScopedTransaction Transaction(FText::FromString(TEXT("Delete node regression")));
			Node->DestroyNode();
		}
		TestFalse(TEXT("Delete removes the node"), Graph->Nodes.Contains(Node));
		Visual->UpdateGraphNode();
		GEditor->UndoTransaction();
		TestTrue(TEXT("Undo delete restores the node"), Graph->Nodes.Contains(Node));
		Visual->UpdateGraphNode();
		TestTrue(TEXT("Undo delete preserves the payload"), FNarrativeEditorUtils::GetNodeInfo(Node) == Info.Get());
		GEditor->RedoTransaction();
		TestFalse(TEXT("Redo delete removes the node again"), Graph->Nodes.Contains(Node));
		Visual->UpdateGraphNode();
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeSetCameraCompilationTest, "IronicRPG.Narrative.Editor.SetCameraCompilation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeSetCameraCompilationTest::RunTest(const FString&)
{
	const FName Name = MakeUniqueObjectName(GetTransientPackage(), UDialogueBlueprint::StaticClass(), TEXT("SetCameraCompilation"));
	TStrongObjectPtr<UDialogueBlueprint> Blueprint(CastChecked<UDialogueBlueprint>(FKismetEditorUtilities::CreateBlueprint(
		UDialogue::StaticClass(), GetTransientPackage(), Name, BPTYPE_Normal, UDialogueBlueprint::StaticClass(),
		UDialogueBlueprintGeneratedClass::StaticClass(), TEXT("SetCameraCompilation"))));
	UEdGraph* Graph = FBlueprintEditorUtils::CreateNewGraph(Blueprint.Get(), UDialogueBlueprint::DialogueGraphName,
		UEdGraph::StaticClass(), UNarrativeGraphSchema::StaticClass());
	FBlueprintEditorUtils::AddUbergraphPage(Blueprint.Get(), Graph);
	Graph->GetSchema()->CreateDefaultNodesForGraph(*Graph);
	FGraphContextMenuBuilder Menu(Graph);
	Graph->GetSchema()->GetGraphContextActions(Menu);
	UNarrativeSetCameraNode* Camera = nullptr;
	for (int32 Index = 0; Index < Menu.GetNumActions(); ++Index)
	{
		const auto Action = StaticCastSharedPtr<FNewNodeAction>(Menu.GetSchemaAction(Index));
		if (Action->NodeClass != UNarrativeSetCameraNode::StaticClass()) { continue; }
		TestEqual(TEXT("Set Camera belongs to Presentation Nodes"), Action->GetCategory().ToString(), FString(TEXT("Presentation Nodes")));
		Camera = CastChecked<UNarrativeSetCameraNode>(Action->PerformAction(Graph, nullptr, FVector2D(200, 0)));
	}
	if (!TestNotNull(TEXT("The actual menu creates Set Camera"), Camera)) { return false; }
	auto* Info = Camera->GetNodeInfoAs<UNarrativeSetCameraNodeInfo>();
	const auto Visual = Camera->CreateVisualWidget();
	TestTrue(TEXT("Camera node explains how subsequent nodes retain its shot"),
		NarrativeCompilationTests::ReadWidgetText(Visual.ToSharedRef()).Contains(TEXT("KeepCurrent")));
	Info->CameraShot.Mode = EDialogueCameraMode::Actor;
	Info->CameraShot.Target = EDialogueCameraTarget::Player;
	Info->CameraShot.FieldOfView = 47.0f;
	TestTrue(TEXT("The same visual updates to its player target"),
		NarrativeCompilationTests::ReadWidgetText(Visual.ToSharedRef()).Contains(TEXT("Actor: Player")));
	FNewNodeAction LineAction(FText(), FText(), FText(), UNarrativeDialogueNode::StaticClass());
	auto* Line = CastChecked<UNarrativeDialogueNode>(LineAction.PerformAction(Graph, nullptr, FVector2D(400, 0)));
	Line->GetNodeInfoAs<UNarrativeDialogueNodeInfo>()->CameraShot.Mode = EDialogueCameraMode::KeepCurrent;
	Line->GetNodeInfoAs<UNarrativeDialogueNodeInfo>()->DialogueLine.DialogueText = FText::FromString(TEXT("after camera"));
	Graph->Nodes[0]->Pins[0]->MakeLinkTo(Camera->Pins[0]);
	Camera->Pins[1]->MakeLinkTo(Line->Pins[0]);
	Blueprint->GeneratedClass->GetDefaultObject<UDialogue>()->bAllowReplay = true;
	FKismetEditorUtilities::CompileBlueprint(Blueprint.Get());
	TestEqual(TEXT("Set Camera graph compiles"), Blueprint->Status, BS_UpToDate);
	const auto* Runtime = CastChecked<UDialogueBlueprintGeneratedClass>(Blueprint->GeneratedClass)->RuntimeGraph.Get();
	const auto* Compiled = CastChecked<UNarrativeSetCameraNodeInfo>(Runtime->EntryNode->OutputPins[0]->Connection->Parent->NodeInfo);
	TestTrue(TEXT("Compiler copies the camera payload"), Compiled != Info);
	TestEqual(TEXT("Compiler preserves the shot framing"), Compiled->CameraShot.FieldOfView, 47.0f);
	TStrongObjectPtr<UNarrativeSystemComponent> Component(NewObject<UNarrativeSystemComponent>());
	TestTrue(TEXT("Compiled graph plays with camera opt-out"), Component->BeginDialogue(Blueprint->GeneratedClass.Get()));
	TestEqual(TEXT("Set Camera flows immediately to the next line"), Component->GetCurrentLine().DialogueText.ToString(), FString(TEXT("after camera")));
	Component->StopDialogue();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeFadeCompilationTest, "IronicRPG.Narrative.Editor.FadeCompilationAndWidgetBindings",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeFadeCompilationTest::RunTest(const FString&)
{
	const FName Name = MakeUniqueObjectName(GetTransientPackage(), UDialogueBlueprint::StaticClass(), TEXT("FadeCompilation"));
	TStrongObjectPtr<UDialogueBlueprint> Blueprint(CastChecked<UDialogueBlueprint>(FKismetEditorUtilities::CreateBlueprint(
		UDialogue::StaticClass(), GetTransientPackage(), Name, BPTYPE_Normal, UDialogueBlueprint::StaticClass(),
		UDialogueBlueprintGeneratedClass::StaticClass(), TEXT("FadeCompilation"))));
	UEdGraph* Graph = FBlueprintEditorUtils::CreateNewGraph(Blueprint.Get(), UDialogueBlueprint::DialogueGraphName,
		UEdGraph::StaticClass(), UNarrativeGraphSchema::StaticClass());
	FBlueprintEditorUtils::AddUbergraphPage(Blueprint.Get(), Graph);
	Graph->GetSchema()->CreateDefaultNodesForGraph(*Graph);
	FGraphContextMenuBuilder Menu(Graph);
	Graph->GetSchema()->GetGraphContextActions(Menu);
	UNarrativeFadeNode* Out = nullptr;
	UNarrativeFadeNode* In = nullptr;
	for (int32 Index = 0; Index < Menu.GetNumActions(); ++Index)
	{
		const auto Action = StaticCastSharedPtr<FNewNodeAction>(Menu.GetSchemaAction(Index));
		if (!Action->NodeClass->IsChildOf(UNarrativeFadeNode::StaticClass())) { continue; }
		TestEqual(TEXT("Fade belongs to Presentation Nodes"), Action->GetCategory().ToString(), FString(TEXT("Presentation Nodes")));
		auto* Node = CastChecked<UNarrativeFadeNode>(Action->PerformAction(Graph, nullptr, FVector2D(Index * 200, 0)));
		if (Node->GetFadeDirection() == EScreenTransitionDirection::FadeOut) { Out = Node; } else { In = Node; }
	}
	if (!TestNotNull(TEXT("Real menu creates Fade Out"), Out) || !TestNotNull(TEXT("Real menu creates Fade In"), In)) { return false; }
	auto* Info = Out->GetNodeInfoAs<UNarrativeFadeNodeInfo>();
	TestEqual(TEXT("Fade Out payload has the correct direction"), Info->Direction, EScreenTransitionDirection::FadeOut);
	TestEqual(TEXT("Fade In payload has the correct direction"),
		In->GetNodeInfoAs<UNarrativeFadeNodeInfo>()->Direction, EScreenTransitionDirection::FadeIn);
	const auto Visual = Out->CreateVisualWidget();
	Info->bWaitForCompletion = false;
	TestTrue(TEXT("The existing visual updates its waiting hint"),
		NarrativeCompilationTests::ReadWidgetText(Visual.ToSharedRef()).Contains(TEXT("Continue during transition")));
	Info->Playback.Duration = 1.25f;
	Graph->Nodes[0]->Pins[0]->MakeLinkTo(Out->Pins[0]);
	Out->Pins[1]->MakeLinkTo(In->Pins[0]);
	FKismetEditorUtilities::CompileBlueprint(Blueprint.Get());
	TestEqual(TEXT("Fade graph compiles"), Blueprint->Status, BS_UpToDate);
	const auto* Runtime = CastChecked<UDialogueBlueprintGeneratedClass>(Blueprint->GeneratedClass)->RuntimeGraph.Get();
	const auto* CompiledOut = Runtime->EntryNode->OutputPins[0]->Connection->Parent;
	const auto* CompiledInfo = CastChecked<UNarrativeFadeNodeInfo>(CompiledOut->NodeInfo);
	TestTrue(TEXT("Compiler copies rather than shares fade data"), CompiledInfo != Info);
	TestEqual(TEXT("Compiler preserves authored timing"), CompiledInfo->Playback.Duration, 1.25f);
	TestFalse(TEXT("Compiler preserves non-waiting behavior"), CompiledInfo->bWaitForCompletion);
	const auto* CompiledIn = CastChecked<UNarrativeFadeNodeInfo>(CompiledOut->OutputPins[0]->Connection->Parent->NodeInfo);
	TestEqual(TEXT("Both shared payloads retain different directions"), CompiledIn->Direction, EScreenTransitionDirection::FadeIn);

	const FName WidgetName = MakeUniqueObjectName(GetTransientPackage(), UWidgetBlueprint::StaticClass(), TEXT("TransitionBindings"));
	TStrongObjectPtr<UWidgetBlueprint> WidgetBP(CastChecked<UWidgetBlueprint>(FKismetEditorUtilities::CreateBlueprint(
		UDialogueTransitionWidget::StaticClass(), GetTransientPackage(), WidgetName, BPTYPE_Normal,
		UWidgetBlueprint::StaticClass(), UWidgetBlueprintGeneratedClass::StaticClass(), TEXT("TransitionBindings"))));
	WidgetBP->WidgetTree = NewObject<UWidgetTree>(WidgetBP.Get());
	WidgetBP->WidgetTree->RootWidget = WidgetBP->WidgetTree->ConstructWidget<UImage>();
	WidgetBP->WidgetVariableNameToGuidMap.Add(WidgetBP->WidgetTree->RootWidget->GetFName(), FGuid::NewGuid());
	for (const FName AnimationName : { FName(TEXT("TransitionInAnimation")), FName(TEXT("TransitionOutAnimation")) })
	{
		auto* Animation = NewObject<UWidgetAnimation>(WidgetBP.Get(), AnimationName);
		Animation->MovieScene = NewObject<UMovieScene>(Animation, AnimationName);
		Animation->MovieScene->SetPlaybackRange(0, 24000);
		WidgetBP->Animations.Add(Animation);
		WidgetBP->WidgetVariableNameToGuidMap.Add(AnimationName, FGuid::NewGuid());
	}
	FKismetEditorUtilities::CompileBlueprint(WidgetBP.Get());
	TestEqual(TEXT("A real Widget Blueprint with the required animations compiles"), WidgetBP->Status, BS_UpToDate);
	TStrongObjectPtr<UDialogueTransitionWidget> Widget(NewObject<UDialogueTransitionWidget>(GetTransientPackage(), WidgetBP->GeneratedClass));
	TestTrue(TEXT("Initialize the generated widget"), Widget->Initialize());
	FString Diagnostic;
	TestTrue(TEXT("BindWidgetAnim fills both native animation properties"), Widget->ValidateTransition(Diagnostic));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeDialogueAnimationAuthoringTest, "IronicRPG.Narrative.Editor.DialogueAnimationOptionalLine",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeDialogueAnimationAuthoringTest::RunTest(const FString&)
{
	const FName Name = MakeUniqueObjectName(GetTransientPackage(), UDialogueBlueprint::StaticClass(), TEXT("DialogueAnimationAuthoring"));
	TStrongObjectPtr<UDialogueBlueprint> Blueprint(CastChecked<UDialogueBlueprint>(FKismetEditorUtilities::CreateBlueprint(
		UDialogue::StaticClass(), GetTransientPackage(), Name, BPTYPE_Normal, UDialogueBlueprint::StaticClass(),
		UDialogueBlueprintGeneratedClass::StaticClass(), TEXT("DialogueAnimationAuthoring"))));
	UEdGraph* Source = FBlueprintEditorUtils::CreateNewGraph(Blueprint.Get(), UDialogueBlueprint::DialogueGraphName,
		UEdGraph::StaticClass(), UNarrativeGraphSchema::StaticClass());
	FBlueprintEditorUtils::AddUbergraphPage(Blueprint.Get(), Source);
	Source->GetSchema()->CreateDefaultNodesForGraph(*Source);
	auto* Start = CastChecked<UNarrativeStartGraphNode>(Source->Nodes[0]);
	FGraphContextMenuBuilder Menu(Source);
	Source->GetSchema()->GetGraphContextActions(Menu);
	TSharedPtr<FNewNodeAction> Generic;
	for (int32 Index = 0; Index < Menu.GetNumActions(); ++Index)
	{
		const auto Action = StaticCastSharedPtr<FNewNodeAction>(Menu.GetSchemaAction(Index));
		if (Action->NodeClass == UNarrativeDialogueNode::StaticClass() && !Action->SpeakerData.SpeakerGuid.IsValid()) { Generic = Action; }
	}
	if (!TestTrue(TEXT("A dialogue/animation node can be created without defining any speakers"), Generic.IsValid())) { return false; }
	auto* Node = CastChecked<UNarrativeDialogueNode>(Generic->PerformAction(Source, nullptr, FVector2D(300, 0)));
	Source->GetSchema()->TryCreateConnection(Start->Pins[0], Node->Pins[0]);
	auto* Info = Node->GetNodeInfoAs<UNarrativeDialogueNodeInfo>();
	TestFalse(TEXT("A newly created node defaults to non-waiting animation"), Info->Animation.bWaitForCompletion);
	TestNull(TEXT("DialogueLine has no enable switch"), FindFProperty<FProperty>(Info->GetClass(), TEXT("bUseDialogueLine")));
	Info->Animation.bWaitForCompletion = true;
	Info->Animation.Montage = FSoftObjectPath(TEXT("/Game/Characters/Mannequins/Animations/Quinn/AM_Stretching.AM_Stretching"));
	Info->Animation.Target = EDialogueAnimationTarget::Player;
	Info->Animation.PlayRate = 1.2f;
	const auto Visual = Node->CreateVisualWidget();
	TestTrue(TEXT("Animation-only configuration has a dedicated hint"),
		NarrativeCompilationTests::ReadWidgetText(Visual.ToSharedRef()).Contains(TEXT("ANIMATION ONLY")));
	TestTrue(TEXT("The hint includes the asset and waiting policy"),
		NarrativeCompilationTests::ReadWidgetText(Visual.ToSharedRef()).Contains(TEXT("Wait for completion")));
	Info->DialogueLine.DialogueText = FText::FromString(TEXT("optional text"));
	TestTrue(TEXT("The same visual can show combined dialogue and animation"),
		NarrativeCompilationTests::ReadWidgetText(Visual.ToSharedRef()).Contains(TEXT("DIALOGUE")));
	Info->DialogueLine.DialogueText = FText::GetEmpty();
	Info->Animation.bWaitForCompletion = false;
	TestTrue(TEXT("The hint reflects non-waiting playback without rebuilding the widget"),
		NarrativeCompilationTests::ReadWidgetText(Visual.ToSharedRef()).Contains(TEXT("Continue without waiting")));
	FKismetEditorUtilities::CompileBlueprint(Blueprint.Get());
	TestEqual(TEXT("Optional dialogue and animation compile"), Blueprint->Status, BS_UpToDate);
	const auto* Class = CastChecked<UDialogueBlueprintGeneratedClass>(Blueprint->GeneratedClass);
	const auto* RuntimeNode = Class->RuntimeGraph->EntryNode->OutputPins[0]->Connection->Parent;
	const auto* Compiled = CastChecked<UNarrativeDialogueNodeInfo>(RuntimeNode->NodeInfo);
	TestFalse(TEXT("An empty compiled line does not require text presentation"), Compiled->HasDialogueLine());
	TestEqual(TEXT("Compiled payload preserves the independently configured montage"), Compiled->Animation.Montage, Info->Animation.Montage);
	TestEqual(TEXT("Compiled payload preserves the animation target"), Compiled->Animation.Target, EDialogueAnimationTarget::Player);
	TestEqual(TEXT("Compiled payload preserves the animation play rate"), Compiled->Animation.PlayRate, 1.2f);
	TestFalse(TEXT("Compiled payload preserves non-waiting playback"), Compiled->Animation.bWaitForCompletion);
	TArray<FDialogueLine> Lines;
	Compiled->GetDialogueLinesForVariableParsing(Lines);
	TestTrue(TEXT("Empty dialogue data does not create variable-parsing work"), Lines.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeSequenceSubtitleAuthoringTest, "IronicRPG.Narrative.Editor.SequenceSubtitleDirectorPayload",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeSequenceSubtitleAuthoringTest::RunTest(const FString&)
{
	TStrongObjectPtr<ULevelSequence> Sequence(NewObject<ULevelSequence>());
	Sequence->Initialize();
	const FName Name = MakeUniqueObjectName(Sequence.Get(), UBlueprint::StaticClass(), TEXT("SubtitleDirector"));
	TStrongObjectPtr<UBlueprint> Blueprint(FKismetEditorUtilities::CreateBlueprint(ULevelSequenceDirector::StaticClass(),
		Sequence.Get(), Name, BPTYPE_Normal, UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass(), TEXT("SubtitleDirector")));
	UEdGraph* Function = FBlueprintEditorUtils::CreateNewGraph(Blueprint.Get(), TEXT("SubtitleNotify"),
		UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
	FBlueprintEditorUtils::AddFunctionGraph(Blueprint.Get(), Function, false, static_cast<UFunction*>(nullptr));
	UK2Node_FunctionEntry* Entry = nullptr;
	for (UEdGraphNode* Node : Function->Nodes) { if (auto* Candidate = Cast<UK2Node_FunctionEntry>(Node)) { Entry = Candidate; } }
	if (!TestNotNull(TEXT("Director event endpoint has a function entry"), Entry)) { return false; }
	FEdGraphPinType PayloadType;
	PayloadType.PinCategory = UEdGraphSchema_K2::PC_Struct;
	PayloadType.PinSubCategoryObject = FDialogueSequenceSubtitle::StaticStruct();
	UEdGraphPin* Payload = Entry->CreateUserDefinedPin(TEXT("Subtitle"), PayloadType, EGPD_Output);
	auto* Call = NewObject<UK2Node_CallFunction>(Function);
	UFunction* Show = UNarrativeSequenceLibrary::StaticClass()->FindFunctionByName(TEXT("ShowDialogueSubtitle"));
	Call->SetFromFunction(Show);
	Function->AddNode(Call);
	Call->AllocateDefaultPins();
	const auto* Schema = GetDefault<UEdGraphSchema_K2>();
	TestTrue(TEXT("Endpoint forwards its editable payload"), Schema->TryCreateConnection(Payload, Call->FindPinChecked(TEXT("Subtitle"))));
	TestTrue(TEXT("Endpoint invokes the request"),
		Schema->TryCreateConnection(Entry->FindPinChecked(UEdGraphSchema_K2::PN_Then), Call->GetExecPin()));
	TestEqual(TEXT("Director Self is the default sequence context"), Show->GetMetaData(TEXT("DefaultToSelf")), FString(TEXT("SequenceContext")));
	FKismetEditorUtilities::CompileBlueprint(Blueprint.Get());
	TestEqual(TEXT("The real Director Blueprint with a subtitle payload compiles"), Blueprint->Status, BS_UpToDate);
	UFunction* Endpoint = Blueprint->GeneratedClass->FindFunctionByName(TEXT("SubtitleNotify"));
	if (!TestNotNull(TEXT("Compiled endpoint is callable from Sequencer"), Endpoint)) { return false; }
	const auto* Property = FindFProperty<FStructProperty>(Endpoint, TEXT("Subtitle"));
	TestTrue(TEXT("Localized subtitle data survives as an endpoint payload"),
		Property && Property->Struct == FDialogueSequenceSubtitle::StaticStruct());
	const auto* SpeakerId = FindFProperty<FStructProperty>(FDialogueSequenceSubtitle::StaticStruct(), TEXT("SpeakerId"));
	TestTrue(TEXT("The payload uses the existing Character asset picker"), SpeakerId && SpeakerId->GetMetaData(TEXT("IdType")) == TEXT("Character"));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeMoveSpeakerCompilationTest, "IronicRPG.Narrative.Movement.EditorCompilation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeMoveSpeakerCompilationTest::RunTest(const FString&)
{
	const FName Name = MakeUniqueObjectName(GetTransientPackage(), UDialogueBlueprint::StaticClass(), TEXT("MoveSpeakerCompilation"));
	TStrongObjectPtr<UDialogueBlueprint> Blueprint(CastChecked<UDialogueBlueprint>(FKismetEditorUtilities::CreateBlueprint(
		UDialogue::StaticClass(), GetTransientPackage(), Name, BPTYPE_Normal, UDialogueBlueprint::StaticClass(),
		UDialogueBlueprintGeneratedClass::StaticClass(), TEXT("MoveSpeakerCompilation"))));
	auto* Definition = Blueprint->GeneratedClass->GetDefaultObject<UDialogue>();
	FSpeakerData& Speaker = Definition->Speakers.AddDefaulted_GetRef();
	Speaker.SpeakerGuid = FGuid::NewGuid();
	Speaker.SpeakerSource = ESpeakerSource::LiteralName;
	Speaker.SpeakerName = FText::FromString(TEXT("Guard"));
	const FGuid SpeakerId = Speaker.SpeakerGuid;

	UEdGraph* Graph = FBlueprintEditorUtils::CreateNewGraph(Blueprint.Get(), UDialogueBlueprint::DialogueGraphName,
		UEdGraph::StaticClass(), UNarrativeGraphSchema::StaticClass());
	FBlueprintEditorUtils::AddUbergraphPage(Blueprint.Get(), Graph);
	Graph->GetSchema()->CreateDefaultNodesForGraph(*Graph);
	FGraphContextMenuBuilder Menu(Graph);
	Graph->GetSchema()->GetGraphContextActions(Menu);
	UNarrativeMoveSpeakerNode* Move = nullptr;
	for (int32 Index = 0; Index < Menu.GetNumActions(); ++Index)
	{
		const auto Action = StaticCastSharedPtr<FNewNodeAction>(Menu.GetSchemaAction(Index));
		if (Action->NodeClass != UNarrativeMoveSpeakerNode::StaticClass()) { continue; }
		TestEqual(TEXT("Move Speaker belongs to Presentation Nodes"), Action->GetCategory().ToString(), FString(TEXT("Presentation Nodes")));
		Move = CastChecked<UNarrativeMoveSpeakerNode>(Action->PerformAction(Graph, nullptr, FVector2D(200, 0)));
		break;
	}
	if (!TestNotNull(TEXT("The graph menu creates Move Speaker"), Move)) { return false; }
	auto* Info = Move->GetNodeInfoAs<UNarrativeMoveSpeakerNodeInfo>();
	Info->Movement.SpeakerGuid = SpeakerId;
	Info->Movement.PointName = TEXT("Door");
	Graph->Nodes[0]->Pins[0]->MakeLinkTo(Move->Pins[0]);
	FKismetEditorUtilities::CompileBlueprint(Blueprint.Get());
	if (!TestEqual(TEXT("Movement graph compiles"), Blueprint->Status, BS_UpToDate)) { return false; }
	const auto* Runtime = CastChecked<UDialogueBlueprintGeneratedClass>(Blueprint->GeneratedClass)->RuntimeGraph.Get();
	const auto* Node = Runtime->EntryNode->OutputPins[0]->Connection->Parent;
	const auto* Exported = CastChecked<UNarrativeMoveSpeakerNodeInfo>(Node->NodeInfo);
	TestEqual(TEXT("Speaker binding is compiled"), Exported->Movement.SpeakerGuid, SpeakerId);
	TestEqual(TEXT("Point name is compiled"), Exported->Movement.PointName, FName(TEXT("Door")));
	TestEqual(TEXT("Arrival is output zero"), Node->OutputPins[0]->PinName, FName(TEXT("Arrived")));
	TestEqual(TEXT("Failure is output one"), Node->OutputPins[1]->PinName, FName(TEXT("Failed")));
	TestTrue(TEXT("Node summary names the destination"), NarrativeCompilationTests::ReadWidgetText(Move->CreateVisualWidget().ToSharedRef())
		.Contains(TEXT("Door")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeKeepStoryModeAuthoringTest, "IronicRPG.Narrative.Editor.KeepStoryModeParticipants",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeKeepStoryModeAuthoringTest::RunTest(const FString&)
{
	const FName Name = MakeUniqueObjectName(GetTransientPackage(), UDialogueBlueprint::StaticClass(), TEXT("KeepStoryMode"));
	TStrongObjectPtr<UDialogueBlueprint> Blueprint(CastChecked<UDialogueBlueprint>(FKismetEditorUtilities::CreateBlueprint(
		UDialogue::StaticClass(), GetTransientPackage(), Name, BPTYPE_Normal, UDialogueBlueprint::StaticClass(),
		UDialogueBlueprintGeneratedClass::StaticClass(), TEXT("KeepStoryMode"))));
	auto* Definition = Blueprint->GeneratedClass->GetDefaultObject<UDialogue>();
	auto& Speaker = Definition->Speakers.AddDefaulted_GetRef();
	Speaker.SpeakerGuid = FGuid::NewGuid();
	Speaker.SpeakerSource = ESpeakerSource::LiteralName;
	Speaker.SpeakerName = FText::FromString(TEXT("Retained Guide"));
	const FGuid SpeakerId = Speaker.SpeakerGuid;
	auto* Graph = FBlueprintEditorUtils::CreateNewGraph(Blueprint.Get(), UDialogueBlueprint::DialogueGraphName,
		UEdGraph::StaticClass(), UNarrativeGraphSchema::StaticClass());
	FBlueprintEditorUtils::AddUbergraphPage(Blueprint.Get(), Graph);
	Graph->GetSchema()->CreateDefaultNodesForGraph(*Graph);
	auto* Mode = NewObject<UNarrativeInteractionModeNode>(Graph);
	Mode->CreateNewGuid();
	Mode->AllocateDefaultPins();
	Graph->AddNode(Mode);
	Graph->Nodes[0]->Pins[0]->MakeLinkTo(Mode->Pins[0]);
	auto* Info = Mode->GetNodeInfoAs<UNarrativeInteractionModeNodeInfo>();
	Info->InteractionMode = EDialogueInteractionMode::FreeMovement;
	Info->KeepStoryModeParticipants.AddDefaulted_GetRef().SpeakerGuid = SpeakerId;
	FDialogueStoryModeParticipant Tag;
	Tag.Source = EDialogueStoryModeParticipantSource::ParticipantTag;
	Tag.ParticipantTag = TEXT("Witnesses");
	Info->KeepStoryModeParticipants.Add(Tag);
	FKismetEditorUtilities::CompileBlueprint(Blueprint.Get());
	if (!TestEqual(TEXT("Selective story mode compiles"), Blueprint->Status, BS_UpToDate)) { return false; }
	const auto* Runtime = CastChecked<UDialogueBlueprintGeneratedClass>(Blueprint->GeneratedClass)->RuntimeGraph.Get();
	const auto* Exported = CastChecked<UNarrativeInteractionModeNodeInfo>(Runtime->EntryNode->OutputPins[0]->Connection->Parent->NodeInfo);
	TestEqual(TEXT("Both selectors survive runtime export"), Exported->KeepStoryModeParticipants.Num(), 2);
	TestEqual(TEXT("Speaker identity survives export"), Exported->KeepStoryModeParticipants[0].SpeakerGuid, SpeakerId);
	TestEqual(TEXT("Participant tag survives export"), Exported->KeepStoryModeParticipants[1].ParticipantTag, FName(TEXT("Witnesses")));
	TestTrue(TEXT("Graph summarizes retained actor selectors"), NarrativeCompilationTests::ReadWidgetText(Mode->CreateVisualWidget().ToSharedRef())
		.Contains(TEXT("Keep Story Mode: 2")));
	auto FindRow = [](auto&& Self, const TArray<TSharedRef<IDetailTreeNode>>& Nodes, FName Property) -> TSharedPtr<IDetailTreeNode>
	{
		for (const auto& Node : Nodes)
		{
			const auto Handle = Node->CreatePropertyHandle();
			if (Handle && Handle->GetProperty() && Handle->GetProperty()->GetFName() == Property) { return Node; }
			TArray<TSharedRef<IDetailTreeNode>> Children;
			Node->GetChildren(Children);
			if (auto Found = Self(Self, Children, Property)) { return Found; }
		}
		return nullptr;
	};
	const auto Rows = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"))
		.CreatePropertyRowGenerator(FPropertyRowGeneratorArgs());
	Rows->SetObjects({ Info });
	const auto SpeakerRow = FindRow(FindRow, Rows->GetRootTreeNodes(), TEXT("SpeakerGuid"));
	if (!TestTrue(TEXT("Real Details exposes the Speaker selector"), SpeakerRow.IsValid())) { return false; }
	const auto ValueWidget = SpeakerRow->CreateNodeWidgets().ValueWidget;
	TestTrue(TEXT("Shared Speaker dropdown shows its dialogue role"), ValueWidget.IsValid() &&
		NarrativeCompilationTests::ReadWidgetText(ValueWidget.ToSharedRef()).Contains(TEXT("Retained Guide")));
	FString Diagnostic;
	Info->KeepStoryModeParticipants[0].SpeakerGuid = FGuid::NewGuid();
	TestFalse(TEXT("Unknown Speaker identities are rejected"), Info->Validate(Blueprint->GeneratedClass->GetDefaultObject<UDialogue>(), Diagnostic));
	AddExpectedError(TEXT("Keep Story Mode Participants entry 1 requires"), EAutomationExpectedErrorFlags::Contains, 1);
	FCompilerResultsLog Results;
	FKismetEditorUtilities::CompileBlueprint(Blueprint.Get(), EBlueprintCompileOptions::None, &Results);
	TestEqual(TEXT("Invalid role produces a compile error"), Blueprint->Status, BS_Error);
	Info->KeepStoryModeParticipants[0].SpeakerGuid = SpeakerId;
	Info->KeepStoryModeParticipants[1].ParticipantTag = NAME_None;
	TestFalse(TEXT("Empty tag selectors are rejected"), Info->Validate(Blueprint->GeneratedClass->GetDefaultObject<UDialogue>(), Diagnostic));
	Info->InteractionMode = EDialogueInteractionMode::Focused;
	TestTrue(TEXT("Focused ignores its hidden keep-list settings"), Info->Validate(nullptr, Diagnostic));
	const auto FocusedRows = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"))
		.CreatePropertyRowGenerator(FPropertyRowGeneratorArgs());
	FocusedRows->SetObjects({ Info });
	TestFalse(TEXT("Focused Details hides the FreeMovement keep list"),
		FindRow(FindRow, FocusedRows->GetRootTreeNodes(), TEXT("KeepStoryModeParticipants")).IsValid());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSequenceEnemyGroupAuthoringTest, "IronicRPG.Narrative.Editor.EnemyGroupSpawnablePicker",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSequenceEnemyGroupAuthoringTest::RunTest(const FString&)
{
	TStrongObjectPtr<ULevelSequence> Sequence(NewObject<ULevelSequence>());
	Sequence->Initialize();
	const FGuid Binding = Sequence->GetMovieScene()->AddSpawnable(TEXT("Future Enemy"), *GetMutableDefault<AActor>());
	TStrongObjectPtr<UNarrativeCutsceneNodeInfo> Info(NewObject<UNarrativeCutsceneNodeInfo>());
	Info->Cutscene = Sequence.Get();
	auto& GroupBinding = Info->EnemyGroupBindings.AddDefaulted_GetRef();
	GroupBinding.BindingId = Binding;
	GroupBinding.EnemyGroupReference = TSoftObjectPtr<AEnemyGroup>(FSoftObjectPath(TEXT("/Game/Tests/Encounter.Encounter:PersistentLevel.EnemyGroup")));
	FString Diagnostic;
	TestTrue(TEXT("A root Spawnable is a valid future enemy binding"), Info->ValidateEnemyGroupBindings(Diagnostic));
	const auto Rows = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"))
		.CreatePropertyRowGenerator(FPropertyRowGeneratorArgs());
	Rows->SetObjects({ Info.Get() });
	auto Find = [](auto&& Self, const TArray<TSharedRef<IDetailTreeNode>>& Nodes) -> TSharedPtr<IDetailTreeNode>
	{
		for (const auto& Node : Nodes)
		{
			const auto Handle = Node->CreatePropertyHandle();
			if (Handle && Handle->GetProperty() && Handle->GetProperty()->GetFName() == TEXT("BindingId")) { return Node; }
			TArray<TSharedRef<IDetailTreeNode>> Children; Node->GetChildren(Children);
			if (auto Found = Self(Self, Children)) { return Found; }
		}
		return nullptr;
	};
	const auto Row = Find(Find, Rows->GetRootTreeNodes());
	if (!TestTrue(TEXT("Real Details exposes the Spawnable field"), Row.IsValid())) { return false; }
	const auto Widget = Row->CreateNodeWidgets().ValueWidget;
	TestTrue(TEXT("The picker shows the authored LS actor name instead of a raw GUID"), Widget.IsValid() &&
		NarrativeCompilationTests::ReadWidgetText(Widget.ToSharedRef()).Contains(TEXT("Future Enemy")));
	Info->EnemyGroupBindings[0].BindingId = FGuid::NewGuid();
	TestFalse(TEXT("Missing LS bindings are rejected before runtime"), Info->ValidateEnemyGroupBindings(Diagnostic));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeConditionalStartCompilerTest, "IronicRPG.Narrative.ConditionalStarts.Authoring",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeConditionalStartCompilerTest::RunTest(const FString&)
{
	const FName Name = MakeUniqueObjectName(GetTransientPackage(), UDialogueBlueprint::StaticClass(), TEXT("ConditionalStarts"));
	TStrongObjectPtr<UDialogueBlueprint> Blueprint(CastChecked<UDialogueBlueprint>(FKismetEditorUtilities::CreateBlueprint(
		UDialogue::StaticClass(), GetTransientPackage(), Name, BPTYPE_Normal, UDialogueBlueprint::StaticClass(),
		UDialogueBlueprintGeneratedClass::StaticClass(), TEXT("ConditionalStarts"))));
	auto* Graph = FBlueprintEditorUtils::CreateNewGraph(Blueprint.Get(), UDialogueBlueprint::DialogueGraphName,
		UEdGraph::StaticClass(), UNarrativeGraphSchema::StaticClass());
	FBlueprintEditorUtils::AddUbergraphPage(Blueprint.Get(), Graph);
	Graph->GetSchema()->CreateDefaultNodesForGraph(*Graph);
	FGraphContextMenuBuilder Menu(Graph);
	Graph->GetSchema()->GetGraphContextActions(Menu);
	TSharedPtr<FNewNodeAction> Action;
	for (int32 Index = 0; Index < Menu.GetNumActions(); ++Index)
	{
		const auto Candidate = StaticCastSharedPtr<FNewNodeAction>(Menu.GetSchemaAction(Index));
		if (Candidate->NodeClass == UNarrativeConditionalStartNode::StaticClass()) { Action = Candidate; break; }
	}
	if (!TestTrue(TEXT("Conditional Start is in the graph menu"), Action.IsValid())) { return false; }

	auto* First = CastChecked<UNarrativeConditionalStartNode>(Action->PerformAction(Graph, nullptr, FVector2D(0, 150)));
	auto* Second = CastChecked<UNarrativeConditionalStartNode>(Action->PerformAction(Graph, nullptr, FVector2D(0, 300)));
	auto* A = First->GetNodeInfoAs<UNarrativeConditionalStartInfo>();
	auto* B = Second->GetNodeInfoAs<UNarrativeConditionalStartInfo>();
	A->StartName = TEXT("First");
	B->StartName = TEXT("Second");
	TestEqual(TEXT("First priority defaults to zero"), A->Priority, 0);
	TestEqual(TEXT("New priority defaults below existing starts"), B->Priority, -10);
	TestFalse(TEXT("New starts are manual until enabled"), A->bIncludeInAuto);
	TestEqual(TEXT("Conditional Start has one output"), First->Pins.Num(), 1);
	TestEqual(TEXT("The old root is titled Default Start"), Graph->Nodes[0]->GetNodeTitle(ENodeTitleType::FullTitle).ToString(),
		FString(TEXT("Default Start")));

	const FGuid StartId = A->StartId;
	auto* PredicateClass = FindObject<UClass>(nullptr, TEXT("/Script/NarrativeSystemRuntime.NarrativeRuntimeTrueCondition"));
	if (!TestNotNull(TEXT("Native condition fixture is available"), PredicateClass)) { return false; }
	FWorldConditionRPGPredicate Predicate;
	Predicate.Condition = NewObject<URPGCondition>(A, PredicateClass);
	A->EnterConditions.Conditions.AddCondition(FWorldConditionEditable(0, EWorldConditionOperator::Copy, FConstStructView::Make(Predicate)));
	A->bIncludeInAuto = true;
	A->Replay = EDialogueStartReplay::Allow;
	FNewNodeAction LineAction(FText(), FText(), FText(), UNarrativeDialogueNode::StaticClass());
	auto* Line = CastChecked<UNarrativeDialogueNode>(LineAction.PerformAction(Graph, nullptr, FVector2D(260, 150)));
	Line->GetNodeInfoAs<UNarrativeDialogueNodeInfo>()->DialogueLine.DialogueText = FText::FromString(TEXT("Named start line"));
	First->Pins[0]->MakeLinkTo(Line->Pins[0]);
	FKismetEditorUtilities::CompileBlueprint(Blueprint.Get());
	if (!TestEqual(TEXT("Independent named starts compile"), Blueprint->Status, BS_UpToDate)) { return false; }
	const auto Starts = UDialogue::GetDialogueStarts(Blueprint->GeneratedClass.Get());
	if (!TestEqual(TEXT("Both starts are listed"), Starts.Num(), 2)) { return false; }
	TestEqual(TEXT("Authored identity is exported"), Starts[0].StartId, StartId);
	TestEqual(TEXT("Authored name is exported"), Starts[0].Name, FName(TEXT("First")));
	TStrongObjectPtr<UNarrativeSystemComponent> Component(NewObject<UNarrativeSystemComponent>());
	TestTrue(TEXT("Compiled condition permits Auto Start"), Component->BeginDialogue(Blueprint->GeneratedClass.Get()));
	TestEqual(TEXT("Compiled Auto Start runs its linked line"), Component->GetCurrentLine().DialogueText.ToString(), FString(TEXT("Named start line")));
	Component->StopDialogue();

	B->bIncludeInAuto = true;
	B->Priority = A->Priority;
	AddExpectedError(TEXT("Auto Start requires at least one enter condition."), EAutomationExpectedErrorFlags::Contains, 1);
	AddExpectedError(TEXT("shares priority 0 with"), EAutomationExpectedErrorFlags::Contains, 1);
	FCompilerResultsLog Results;
	FKismetEditorUtilities::CompileBlueprint(Blueprint.Get(), EBlueprintCompileOptions::None, &Results);
	TestEqual(TEXT("Duplicate Auto priority is a compile error"), Blueprint->Status, BS_Error);
	bool bFoundConflict = false;
	for (const auto& Message : Results.Messages)
	{ bFoundConflict |= Message->ToText().ToString().Contains(TEXT("shares priority 0 with 'First'")); }
	TestTrue(TEXT("Diagnostic includes the other entry and priority"), bFoundConflict);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeSequenceSpeakerCompilationTest, "IronicRPG.Narrative.Editor.SequenceSpeakerCompilation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeSequenceSpeakerCompilationTest::RunTest(const FString&)
{
	const FName Name = MakeUniqueObjectName(GetTransientPackage(), UDialogueBlueprint::StaticClass(), TEXT("SequenceSpeakerCompilationTest"));
	TStrongObjectPtr<UDialogueBlueprint> Blueprint(CastChecked<UDialogueBlueprint>(FKismetEditorUtilities::CreateBlueprint(
		UDialogue::StaticClass(), GetTransientPackage(), Name, BPTYPE_Normal, UDialogueBlueprint::StaticClass(),
		UDialogueBlueprintGeneratedClass::StaticClass(), TEXT("SequenceSpeakerCompilationTest"))));
	UEdGraph* Graph = FBlueprintEditorUtils::CreateNewGraph(Blueprint.Get(), UDialogueBlueprint::DialogueGraphName,
		UEdGraph::StaticClass(), UNarrativeGraphSchema::StaticClass());
	FBlueprintEditorUtils::AddUbergraphPage(Blueprint.Get(), Graph);
	Graph->GetSchema()->CreateDefaultNodesForGraph(*Graph);
	auto* Start = CastChecked<UNarrativeStartGraphNode>(Graph->Nodes[0]);
	FNewNodeAction CutsceneAction(FText(), FText(), FText(), UNarrativeCutsceneNode::StaticClass());
	auto* Cutscene = CastChecked<UNarrativeCutsceneNode>(CutsceneAction.PerformAction(Graph, nullptr, FVector2D(220, 0)));
	Start->Pins[0]->MakeLinkTo(Cutscene->Pins[0]);

	TStrongObjectPtr<ULevelSequence> Sequence(NewObject<ULevelSequence>());
	Sequence->Initialize();
	UMovieScene* Scene = Sequence->GetMovieScene();
	Scene->SetPlaybackRange(0, 24000);
	const FGuid Binding = Scene->AddSpawnable(TEXT("Guide"), *GetMutableDefault<AActor>());
	const FName Slot(TEXT("Speaker.Guide"));
	Scene->TagBinding(Slot, UE::MovieScene::FFixedObjectBindingID(Binding, MovieSceneSequenceID::Root));
	auto* Info = Cutscene->GetNodeInfoAs<UNarrativeCutsceneNodeInfo>();
	Info->Cutscene = Sequence.Get();

	FCompilerResultsLog Results;
	AddExpectedError(TEXT("Choose a Dialogue Speaker for Sequence Speaker ID 'Guide'"), EAutomationExpectedErrorFlags::Contains, 1);
	FKismetEditorUtilities::CompileBlueprint(Blueprint.Get(), EBlueprintCompileOptions::None, &Results);
	TestTrue(TEXT("Unassigned slot reports a compiler error"), Results.NumErrors > 0);
	TestEqual(TEXT("Unassigned slot marks the Blueprint invalid"), Blueprint->Status, BS_Error);

	const FGuid SpeakerId = FGuid::NewGuid();
	Blueprint->GeneratedClass->GetDefaultObject<UDialogue>()->Speakers.AddDefaulted_GetRef().SpeakerGuid = SpeakerId;
	Info->SpeakerAssignments.Add(Slot, SpeakerId);
	FKismetEditorUtilities::CompileBlueprint(Blueprint.Get());
	TestEqual(TEXT("Valid slot uses the compiled Dialogue Class Defaults"), Blueprint->Status, BS_UpToDate);
	return true;
}

#endif
