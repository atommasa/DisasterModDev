// Copyright Ironic Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "NarrativeAsset.h"
#include "NarrativeEditorUtils.h"
#include "NarrativeGraphSchema.h"
#include "Blueprints/DialogueBlueprintGeneratedClass.h"
#include "Nodes/NarrativeBranchNode.h"
#include "Nodes/NarrativeBranchNodeInfo.h"
#include "EdGraphSchema_K2.h"
#include "K2Node_FunctionResult.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Widgets/Text/STextBlock.h"
#include "UObject/StrongObjectPtr.h"
#include "Assets/NarrativeAssetEditorApp.h"
#include "DetailLayoutBuilder.h"
#include "IDetailCustomization.h"
#include "IDetailsView.h"
#include "PropertyHandle.h"
#include "GraphEditor.h"
#include "EdGraphNode_Comment.h"
#include "SKismetInspector.h"
#include "Nodes/NarrativeDialogueNode.h"
#include "Nodes/NarrativeDialogueNodeInfo.h"
#include "Nodes/NarrativeNodeKnot.h"
#include "Nodes/NarrativeStartGraphNode.h"

namespace NarrativeBranchPresentationTests
{
	FString ReadText(const TSharedRef<SWidget>& Widget)
	{
		FString Text;
		if (Widget->GetType() == FName(TEXT("STextBlock")))
		{
			Text = StaticCastSharedRef<STextBlock>(Widget)->GetText().ToString() + TEXT("\n");
		}
		FChildren* Children = Widget->GetChildren();
		for (int32 Index = 0; Index < Children->Num(); ++Index)
		{
			Text += ReadText(Children->GetChildAt(Index));
		}
		return Text;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeBranchPresentationTest, "IronicRPG.Narrative.Editor.BranchConditionPresentation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeBranchPresentationTest::RunTest(const FString&)
{
	const FName Name = MakeUniqueObjectName(GetTransientPackage(), UDialogueBlueprint::StaticClass(), TEXT("BranchPresentationTest"));
	TStrongObjectPtr<UDialogueBlueprint> Blueprint(CastChecked<UDialogueBlueprint>(FKismetEditorUtilities::CreateBlueprint(
		UDialogue::StaticClass(), GetTransientPackage(), Name, BPTYPE_Normal, UDialogueBlueprint::StaticClass(),
		UDialogueBlueprintGeneratedClass::StaticClass(), TEXT("BranchPresentationTest"))));
	UEdGraph* Graph = FBlueprintEditorUtils::CreateNewGraph(Blueprint.Get(), UDialogueBlueprint::DialogueGraphName,
		UEdGraph::StaticClass(), UNarrativeGraphSchema::StaticClass());
	FBlueprintEditorUtils::AddUbergraphPage(Blueprint.Get(), Graph);
	auto* Branch = NewObject<UNarrativeBranchNode>(Graph);
	Branch->CreateNewGuid();
	Branch->AllocateDefaultPins();
	Graph->AddNode(Branch);
	auto* Info = Branch->GetNodeInfoAs<UNarrativeBranchNodeInfo>();
	TSharedRef<SNarrativeBranchNode> Visual = SNew(SNarrativeBranchNode, Branch);
	const TSharedRef<SWidget> Content = Visual->CreateNodeNodeCenterContent();
	auto Read = [&Content]() { return NarrativeBranchPresentationTests::ReadText(Content); };
	TestTrue(TEXT("Missing object is reported"), Read().Contains(TEXT("NO CONDITION")));
	Info->ImplementationType = EConditionImplementationType::CIT_ConditionFunction;
	TestTrue(TEXT("Missing function identifies BP mode"), Read().Contains(TEXT("BLUEPRINT FUNCTION")));
	const FName BindingName = static_cast<UNarrativeGraphNodeBase*>(Branch)->CreateCallableBindingName();
	UEdGraph* Function = FNarrativeEditorUtils::GetOrCreateFunctionGraph(Blueprint.Get(), BindingName, Branch->GetFunctionAsSignature());
	if (!TestNotNull(TEXT("Authored function graph"), Function)) { return false; }
	TestFalse(TEXT("Existing BP condition must not display NO CONDITION"), Read().Contains(TEXT("NO CONDITION")));
	TestTrue(TEXT("Configured function identifies BP mode"), Read().Contains(TEXT("BLUEPRINT FUNCTION")));
	TestTrue(TEXT("Configured function shows its binding"), Read().Contains(BindingName.ToString()));
	for (UEdGraphNode* Node : Function->Nodes)
	{
		if (UK2Node_FunctionResult* Result = Cast<UK2Node_FunctionResult>(Node))
		{
			UEdGraphPin* ReturnValue = Result->FindPinChecked(TEXT("ReturnValue"));
			ReturnValue->PinType.PinCategory = UEdGraphSchema_K2::PC_Int;
			TestTrue(TEXT("Wrong function signature is invalid"), Read().Contains(TEXT("INVALID CONDITION")));
			ReturnValue->PinType.PinCategory = UEdGraphSchema_K2::PC_Boolean;
			TestFalse(TEXT("Restoring signature refreshes the same visual"), Read().Contains(TEXT("INVALID CONDITION")));
		}
	}
	Info->ImplementationType = EConditionImplementationType::CIT_ConditionObject;
	Info->Condition = NewObject<UNarractiveCondition>(Info);
	TestFalse(TEXT("Configured object is present"), Read().Contains(TEXT("NO CONDITION")));
	TestTrue(TEXT("Configured object identifies object mode"), Read().Contains(TEXT("CONDITION OBJECT")));
	TestTrue(TEXT("Object without custom description still has a class label"), Read().Contains(Info->Condition->GetClass()->GetDisplayNameText().ToString()));
	Info->bInverse = true;
	TestTrue(TEXT("Inverse object is visible without custom text"), Read().Contains(TEXT("NOT")));
	Info->Condition = nullptr;
	TestTrue(TEXT("Cleared object refreshes the same visual"), Read().Contains(TEXT("NO CONDITION")));
	Info->Condition = NewObject<UNarractiveCondition>(Info);
	FBlueprintEditorUtils::RemoveGraph(Blueprint.Get(), Function, EGraphRemoveFlags::None);
	Info->ImplementationType = EConditionImplementationType::CIT_ConditionFunction;
	TestTrue(TEXT("Deleted function is missing despite leftover object"), Read().Contains(TEXT("NO CONDITION")));
	return true;
}

namespace NarrativeBranchDetailsTests
{
	// Exercise the production editor callbacks without opening or saving an asset tab.
	class FEditor : public NarrativeAssetEditorApp
	{
	public:
		virtual UBlueprint* GetBlueprintObj() const override { return Blueprint.Get(); }
		int32 GetNativeSelectionCount() const { return FBlueprintEditor::GetSelectedNodes().Num(); }

		void Initialize(UBlueprint* InBlueprint)
		{
			Blueprint = InBlueprint;
			AddEditingObject(InBlueprint);
			Inspector = SNew(SKismetInspector)
				.Kismet2(SharedThis(this))
				.OnFinishedChangingProperties(FOnFinishedChangingProperties::FDelegate::CreateSP(
					this, &NarrativeAssetEditorApp::OnFinishedChangingProperties));
			InBlueprint->OnChanged().AddSP(this, &FEditor::OnBlueprintChanged);
		}

	private:
		TWeakObjectPtr<UBlueprint> Blueprint;
	};

	class FDetailsProbe : public IDetailCustomization
	{
	public:
		explicit FDetailsProbe(TSharedPtr<IPropertyHandle>& InMode) : Mode(InMode) {}
		virtual void CustomizeDetails(IDetailLayoutBuilder& Builder) override
		{
			Mode = Builder.GetProperty(GET_MEMBER_NAME_CHECKED(UNarrativeBranchNodeInfo, ImplementationType));
		}

	private:
		TSharedPtr<IPropertyHandle>& Mode;
	};

	class FModeSwitchCommand : public IAutomationLatentCommand
	{
	public:
		explicit FModeSwitchCommand(FAutomationTestBase& InTest) : Test(InTest)
		{
			const FName Name = MakeUniqueObjectName(GetTransientPackage(), UDialogueBlueprint::StaticClass(), TEXT("BranchDetailsTest"));
			Blueprint.Reset(CastChecked<UDialogueBlueprint>(FKismetEditorUtilities::CreateBlueprint(
				UDialogue::StaticClass(), GetTransientPackage(), Name, BPTYPE_Normal, UDialogueBlueprint::StaticClass(),
				UDialogueBlueprintGeneratedClass::StaticClass(), TEXT("BranchDetailsTest"))));
			UEdGraph* Graph = FBlueprintEditorUtils::CreateNewGraph(Blueprint.Get(), UDialogueBlueprint::DialogueGraphName,
				UEdGraph::StaticClass(), UNarrativeGraphSchema::StaticClass());
			FBlueprintEditorUtils::AddUbergraphPage(Blueprint.Get(), Graph);
			Branch = NewObject<UNarrativeBranchNode>(Graph);
			Branch->CreateNewGuid();
			Branch->AllocateDefaultPins();
			Graph->AddNode(Branch);
			Info = Branch->GetNodeInfoAs<UNarrativeBranchNodeInfo>();
			DialogueNode = NewObject<UNarrativeDialogueNode>(Graph);
			DialogueNode->CreateNewGuid();
			DialogueNode->AllocateDefaultPins();
			Graph->AddNode(DialogueNode);
			Knot = NewObject<UNarrativeNodeKnot>(Graph);
			Knot->CreateNewGuid();
			Knot->AllocateDefaultPins();
			Graph->AddNode(Knot);
			Start = NewObject<UNarrativeStartGraphNode>(Graph);
			Start->CreateNewGuid();
			Start->AllocateDefaultPins();
			Graph->AddNode(Start);
			Editor = MakeShared<FEditor>();
			Editor->Initialize(Blueprint.Get());
			View = Editor->GetInspector()->GetPropertyView();
			View->RegisterInstancedCustomPropertyLayout(UNarrativeBranchNodeInfo::StaticClass(),
				FOnGetDetailCustomizationInstance::CreateLambda([this]() { return MakeShared<FDetailsProbe>(Mode); }));
			SGraphEditor::FGraphEditorEvents Events;
			Events.OnSelectionChanged.BindSP(Editor.Get(), &NarrativeAssetEditorApp::OnGraphSelectionChanged);
			Events.OnFocused.BindSP(Editor.Get(), &NarrativeAssetEditorApp::OnGraphEditorFocused);
			GraphWidget = SNew(SGraphEditor).GraphToEdit(Graph).GraphEvents(Events);
			Editor->SetWorkingGraphUI(GraphWidget);
			GraphWidget->SetNodeSelection(Branch, true);

			UEdGraph* FunctionGraph = FBlueprintEditorUtils::CreateNewGraph(Blueprint.Get(), TEXT("OtherGraph"),
				UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
			FBlueprintEditorUtils::AddUbergraphPage(Blueprint.Get(), FunctionGraph);
			Comment = NewObject<UEdGraphNode_Comment>(FunctionGraph);
			Comment->CreateNewGuid();
			FunctionGraph->AddNode(Comment);
			SGraphEditor::FGraphEditorEvents NativeEvents;
			NativeEvents.OnSelectionChanged.BindSP(Editor.Get(), &NarrativeAssetEditorApp::OnSelectedNodesChangedImpl);
			NativeEvents.OnFocused.BindSP(Editor.Get(), &NarrativeAssetEditorApp::OnGraphEditorFocused);
			NativeGraphWidget = SNew(SGraphEditor).GraphToEdit(FunctionGraph).GraphEvents(NativeEvents);
		}

		~FModeSwitchCommand()
		{
			Blueprint->OnChanged().RemoveAll(Editor.Get());
			View->UnregisterInstancedCustomPropertyLayout(UNarrativeBranchNodeInfo::StaticClass());
			View->SetObject(nullptr);
			NativeGraphWidget.Reset();
			GraphWidget.Reset();
			Editor.Reset();
		}

		virtual bool Update() override
		{
			if (LastFrame == GFrameCounter) { return false; }
			LastFrame = GFrameCounter;
			Editor->GetInspector()->Tick(FGeometry(), FPlatformTime::Seconds(), 0.01f);
			View->SetRootExpansionStates(true, true);
			View->Tick(FGeometry(), FPlatformTime::Seconds(), 0.01f);
			if (WaitFrames-- > 0) { return false; }
			WaitFrames = 2;
			if (Step <= 4)
			{
				Test.TestTrue(TEXT("Graph selection survives the mode edit"), GraphWidget->GetSelectedNodes().Contains(Branch));
				Test.TestEqual(TEXT("Blueprint selection matches the narrative graph"), Editor->GetNativeSelectionCount(), 1);
				if (!Test.TestTrue(TEXT("Condition NodeInfo stays open after the Details update"), View->GetSelectedObjects().Contains(Info)))
				{
					return true;
				}
				if (!Test.TestTrue(TEXT("The mode remains editable"), Mode.IsValid() && Mode->IsValidHandle())) { return true; }
				if (Step < 4)
				{
					const auto Value = Step % 2 == 0 ?
						EConditionImplementationType::CIT_ConditionFunction : EConditionImplementationType::CIT_ConditionObject;
					Test.TestTrue(TEXT("The Details mode edit succeeds"), Mode->SetValue(static_cast<uint8>(Value)) == FPropertyAccess::Success);
					// Include the native Blueprint refresh that can follow a property edit.
					Editor->RefreshEditors();
					++Step;
					return false;
				}
				Test.TestEqual(TEXT("NodeInfo identity survives"), Branch->GetNodeInfoAs<UNarrativeBranchNodeInfo>(), Info);
				GraphWidget->ClearSelectionSet();
				GraphWidget->SetNodeSelection(DialogueNode, true);
				Editor->RefreshEditors();
			}
			else if (Step == 5)
			{
				Test.TestTrue(TEXT("Selecting Dialogue shows its NodeInfo"),
					View->GetSelectedObjects().Contains(DialogueNode->GetNarrativeNodeInfo()));
				GraphWidget->ClearSelectionSet();
				Editor->RefreshEditors();
			}
			else if (Step == 6)
			{
				Test.TestTrue(TEXT("Deselecting really clears Details"), View->GetSelectedObjects().IsEmpty());
				GraphWidget->SetNodeSelection(Branch, true);
			}
			else if (Step == 7)
			{
				Test.TestTrue(TEXT("Condition can be selected again"), View->GetSelectedObjects().Contains(Info));
				// Keep the narrative selection while the user switches to an ordinary Blueprint graph.
				Editor->OnGraphEditorFocused(NativeGraphWidget.ToSharedRef());
				NativeGraphWidget->SetNodeSelection(Comment, true);
			}
			else if (Step == 8)
			{
				Test.TestTrue(TEXT("Native graph callback does not reuse stale narrative selection"), View->GetSelectedObjects().Contains(Comment));
				Editor->RefreshEditors();
			}
			else if (Step == 9)
			{
				Test.TestTrue(TEXT("Native graph refresh keeps native Details"), View->GetSelectedObjects().Contains(Comment));
				Editor->OnGraphEditorFocused(GraphWidget.ToSharedRef());
				Editor->RefreshEditors();
			}
			else if (Step == 10)
			{
				Test.TestTrue(TEXT("Returning to the narrative graph restores Condition Details"), View->GetSelectedObjects().Contains(Info));
				GraphWidget->ClearSelectionSet();
				GraphWidget->SetNodeSelection(Knot, true);
				Editor->RefreshEditors();
			}
			else if (Step == 11)
			{
				Test.TestFalse(TEXT("Reroute does not expose its preview payload"), View->GetSelectedObjects().Contains(Knot->GetNarrativeNodeInfo()));
				Test.TestTrue(TEXT("Reroute uses native node Details"), View->GetSelectedObjects().Contains(Knot));
				Editor->RefreshEditors();
			}
			else if (Step == 12)
			{
				Test.TestTrue(TEXT("Reroute refresh retains native Details"), View->GetSelectedObjects().Contains(Knot));
				GraphWidget->ClearSelectionSet();
				GraphWidget->SetNodeSelection(Start, true);
				Editor->RefreshEditors();
			}
			else
			{
				Test.TestTrue(TEXT("Start uses native node Details"), View->GetSelectedObjects().Contains(Start));
				Test.TestFalse(TEXT("Start does not expose its preview payload"), View->GetSelectedObjects().Contains(Start->GetNarrativeNodeInfo()));
				return true;
			}
			++Step;
			return false;
		}

	private:
		FAutomationTestBase& Test;
		TStrongObjectPtr<UDialogueBlueprint> Blueprint;
		UNarrativeBranchNode* Branch = nullptr;
		UNarrativeBranchNodeInfo* Info = nullptr;
		UNarrativeDialogueNode* DialogueNode = nullptr;
		UEdGraphNode_Comment* Comment = nullptr;
		UNarrativeNodeKnot* Knot = nullptr;
		UNarrativeStartGraphNode* Start = nullptr;
		TSharedPtr<FEditor> Editor;
		TSharedPtr<SGraphEditor> GraphWidget;
		TSharedPtr<SGraphEditor> NativeGraphWidget;
		TSharedPtr<IDetailsView> View;
		TSharedPtr<IPropertyHandle> Mode;
		uint64 LastFrame = MAX_uint64;
		int32 WaitFrames = 2;
		int32 Step = 0;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeBranchDetailsTest, "IronicRPG.Narrative.Editor.BranchDetailsModeSelection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeBranchDetailsTest::RunTest(const FString&)
{
	FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<NarrativeBranchDetailsTests::FModeSwitchCommand>(*this));
	return true;
}

#endif
