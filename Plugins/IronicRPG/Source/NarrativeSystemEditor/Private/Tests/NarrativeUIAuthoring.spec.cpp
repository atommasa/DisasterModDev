// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "NarrativeAsset.h"
#include "NarrativeGraphSchema.h"
#include "Blueprints/DialogueBlueprintGeneratedClass.h"
#include "Nodes/NarrativeStartGraphNode.h"
#include "Nodes/NarrativeShowUINode.h"
#include "Nodes/NarrativeShowUINodeInfo.h"
#include "Narrative/NarrativeNodeEvents.h"
#include "NarrativeRuntimeGraph.h"
#include "WidgetBlueprint.h"
#include "Blueprint/WidgetBlueprintGeneratedClass.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Image.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "K2Node_CustomEvent.h"
#include "EdGraphSchema_K2.h"
#include "UObject/UnrealType.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "Editor.h"
#include "ScopedTransaction.h"
#include "UObject/StrongObjectPtr.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeUIAuthoringTest, "IronicRPG.Narrative.UI.Editor.WidgetCompileExportAndNotification",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeUIAuthoringTest::RunTest(const FString&)
{
	const FName WidgetName = MakeUniqueObjectName(GetTransientPackage(), UWidgetBlueprint::StaticClass(), TEXT("PresentationTest"));
	TStrongObjectPtr<UWidgetBlueprint> Widget(CastChecked<UWidgetBlueprint>(FKismetEditorUtilities::CreateBlueprint(
		UNarrativePresentationWidget::StaticClass(), GetTransientPackage(), WidgetName, BPTYPE_Normal,
		UWidgetBlueprint::StaticClass(), UWidgetBlueprintGeneratedClass::StaticClass(), TEXT("PresentationTest"))));
	Widget->WidgetTree = NewObject<UWidgetTree>(Widget.Get());
	Widget->WidgetTree->RootWidget = Widget->WidgetTree->ConstructWidget<UImage>();
	Widget->WidgetVariableNameToGuidMap.Add(Widget->WidgetTree->RootWidget->GetFName(), FGuid::NewGuid());
	FKismetEditorUtilities::CompileBlueprint(Widget.Get());
	TestEqual(TEXT("Actual Widget Blueprint compiles"), Widget->Status, BS_UpToDate);
	const FName Name = MakeUniqueObjectName(GetTransientPackage(), UDialogueBlueprint::StaticClass(), TEXT("ShowUITest"));
	TStrongObjectPtr<UDialogueBlueprint> BP(CastChecked<UDialogueBlueprint>(FKismetEditorUtilities::CreateBlueprint(
		UDialogue::StaticClass(), GetTransientPackage(), Name, BPTYPE_Normal, UDialogueBlueprint::StaticClass(),
		UDialogueBlueprintGeneratedClass::StaticClass(), TEXT("ShowUITest"))));
	auto* Graph = FBlueprintEditorUtils::CreateNewGraph(BP.Get(), UDialogueBlueprint::DialogueGraphName,
		UEdGraph::StaticClass(), UNarrativeGraphSchema::StaticClass());
	FBlueprintEditorUtils::AddUbergraphPage(BP.Get(), Graph);
	Graph->GetSchema()->CreateDefaultNodesForGraph(*Graph);
	FGraphContextMenuBuilder Menu(Graph); Graph->GetSchema()->GetGraphContextActions(Menu);
	UNarrativeShowUINode* Node = nullptr;
	for (int32 Index = 0; Index < Menu.GetNumActions(); ++Index)
	{
		const auto Action = StaticCastSharedPtr<FNewNodeAction>(Menu.GetSchemaAction(Index));
		if (Action->NodeClass != UNarrativeShowUINode::StaticClass()) { continue; }
		TestEqual(TEXT("Presentation category"), Action->GetCategory().ToString(), FString(TEXT("Presentation Nodes")));
		Node = CastChecked<UNarrativeShowUINode>(Action->PerformAction(Graph, nullptr, FVector2D(200, 0)));
		break;
	}
	if (!TestNotNull(TEXT("Real action creates Show UI"), Node)) { return false; }
	TestEqual(TEXT("One input and output"), Node->Pins.Num(), 2);
	auto* Info = Node->GetNodeInfoAs<UNarrativeShowUINodeInfo>();
	Info->WidgetClass = Widget->GeneratedClass;
	Info->ContextData = Widget.Get();
	FString Diagnostic;
	TestTrue(TEXT("Concrete Widget Blueprint accepted"), Info->ValidatePresentation(Diagnostic));
	TestFalse(TEXT("Cancel disabled"), Info->bAllowCancel);
	TestEqual(TEXT("Modal by default"), Info->Layer, ERPGUILayer::Modal);
	TestTrue(TEXT("Visual safe"), Node->CreateVisualWidget().IsValid());
	{
		FScopedTransaction Transaction(NSLOCTEXT("ShowUI", "EditCancel", "Edit Show UI cancellation"));
		Info->Modify(); Info->bAllowCancel = true;
	}
	GEditor->UndoTransaction(); TestFalse(TEXT("Undo restores flag"), Info->bAllowCancel);
	GEditor->RedoTransaction(); TestTrue(TEXT("Redo restores flag"), Info->bAllowCancel);
	const FName Binding = Node->CreateCallableBindingName();
	auto* Event = Node->CreateOrFocusCustomEvent(Binding);
	if (!TestNotNull(TEXT("Common binding creates event"), Event)) { return false; }
	auto* Result = Event->FindPin(TEXT("Result"));
	TestTrue(TEXT("Typed result enum pin"), Result && Result->PinType.PinSubCategoryObject == StaticEnum<ENarrativeUIResult>());
	Graph->Nodes[0]->Pins[0]->MakeLinkTo(Node->Pins[0]);
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(BP.Get());
	FKismetEditorUtilities::CompileBlueprint(BP.Get());
	TestEqual(TEXT("Dialogue with page and event compiles"), BP->Status, BS_UpToDate);
	const auto* Runtime = CastChecked<UDialogueBlueprintGeneratedClass>(BP->GeneratedClass)->RuntimeGraph.Get();
	if (!TestNotNull(TEXT("Runtime export"), Runtime)) { return false; }
	const auto* Copy = CastChecked<UNarrativeShowUINodeInfo>(Runtime->EntryNode->OutputPins[0]->Connection->Parent->NodeInfo);
	TestEqual(TEXT("Widget exported"), Copy->WidgetClass.Get(), Widget->GeneratedClass.Get());
	TestEqual(TEXT("Payload exported"), Copy->ContextData.Get(), static_cast<UObject*>(Widget.Get()));
	TestTrue(TEXT("Cancel flag exported"), Copy->bAllowCancel);
	TestTrue(TEXT("Compiled event matches runtime"), UNarrativeNodeEventSignatures::Matches(
		BP->GeneratedClass->FindFunctionByName(Binding), UNarrativeNodeEventSignatures::Find(Copy)));
	GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->CloseAllEditorsForAsset(BP.Get());
	return true;
}
#endif
