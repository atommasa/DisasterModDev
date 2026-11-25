// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS

#include "Misc/AutomationTest.h"
#include "Assets/NarrativeAssetEditorApp.h"
#include "NarrativeAsset.h"
#include "NarrativeGraphSchema.h"
#include "Blueprints/DialogueBlueprintGeneratedClass.h"
#include "Nodes/NarrativeDialogueNode.h"
#include "Nodes/NarrativeDialogueNodeInfo.h"
#include "Nodes/NarrativePlayerOptionsNode.h"
#include "Nodes/NarrativePlayerOptionsNodeInfo.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "DetailLayoutBuilder.h"
#include "IDetailCustomization.h"
#include "IDetailsView.h"
#include "PropertyHandle.h"
#include "SKismetInspector.h"
#include "GraphEditor.h"
#include "Editor.h"
#include "Editor/Transactor.h"
#include "Framework/Commands/GenericCommands.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "UObject/StrongObjectPtr.h"
#include "Framework/Application/SlateApplication.h"
#include "Widgets/Docking/SDockTab.h"

namespace NarrativeUndoHistory
{
    TSharedPtr<SWidget> FindWidget(const TSharedRef<SWidget>& Root, FName Type)
    {
        if (Root->GetType() == Type) { return Root; }
        FChildren* Children = Root->GetChildren();
        for (int32 Index = 0; Index < Children->Num(); ++Index)
        {
            if (TSharedPtr<SWidget> Found = FindWidget(Children->GetChildAt(Index), Type)) { return Found; }
        }
        return nullptr;
    }

    class FProbe : public IDetailCustomization
    {
    public:
        FProbe(TSharedPtr<IPropertyHandle>& InText, TSharedPtr<IPropertyHandle>& InEnabled,
            TSharedPtr<IPropertyHandle>& InOptions) : Text(InText), Enabled(InEnabled), Options(InOptions) {}
        virtual void CustomizeDetails(IDetailLayoutBuilder& Builder) override
        {
            Enabled = Builder.GetProperty(TEXT("bEnabledInEditor"), UNarrativeNodeInfo::StaticClass());
            TArray<TWeakObjectPtr<UObject>> Objects;
            Builder.GetObjectsBeingCustomized(Objects);
            if (!Objects.IsEmpty() && Objects[0]->IsA<UNarrativeDialogueNodeInfo>())
            {
                Text = Builder.GetProperty(TEXT("DialogueLine"))->GetChildHandle(TEXT("DialogueText"));
            }
            else if (!Objects.IsEmpty() && Objects[0]->IsA<UNarrativePlayerOptionsNodeInfo>())
            {
                Options = Builder.GetProperty(TEXT("Options"));
            }
        }
    private:
        TSharedPtr<IPropertyHandle>& Text;
        TSharedPtr<IPropertyHandle>& Enabled;
        TSharedPtr<IPropertyHandle>& Options;
    };

    class FSequence : public IAutomationLatentCommand
    {
    public:
        explicit FSequence(FAutomationTestBase& InTest, bool bInRouteSlate = false) : Test(InTest), bRouteSlate(bInRouteSlate)
        {
            const FName Name = MakeUniqueObjectName(GetTransientPackage(), UDialogueBlueprint::StaticClass(), TEXT("UndoHistory"));
            Blueprint.Reset(CastChecked<UDialogueBlueprint>(FKismetEditorUtilities::CreateBlueprint(
                UDialogue::StaticClass(), GetTransientPackage(), Name, BPTYPE_Normal, UDialogueBlueprint::StaticClass(),
                UDialogueBlueprintGeneratedClass::StaticClass(), TEXT("UndoHistory"))));
            UEdGraph* Graph = FBlueprintEditorUtils::CreateNewGraph(Blueprint.Get(), UDialogueBlueprint::DialogueGraphName,
                UEdGraph::StaticClass(), UNarrativeGraphSchema::StaticClass());
            FBlueprintEditorUtils::AddUbergraphPage(Blueprint.Get(), Graph);
            Graph->GetSchema()->CreateDefaultNodesForGraph(*Graph);
            Blueprint->bIsNewlyCreated = false;
            Editor = MakeShared<NarrativeAssetEditorApp>();
            Editor->InitBlueprintEditor(EToolkitMode::Standalone, nullptr, {Blueprint.Get()}, false);
            View = Editor->GetInspector()->GetPropertyView();
            const auto Factory = FOnGetDetailCustomizationInstance::CreateLambda([this]()
            {
                return MakeShared<FProbe>(Text, Enabled, Options);
            });
            View->RegisterInstancedCustomPropertyLayout(UNarrativeDialogueNodeInfo::StaticClass(), Factory);
            View->RegisterInstancedCustomPropertyLayout(UNarrativePlayerOptionsNodeInfo::StaticClass(), Factory);
            if (bRouteSlate)
            {
                const TSharedPtr<SDockTab> Tab = Editor->OpenDocument(Graph, FDocumentTracker::OpenNewDocument);
                if (Tab) { GraphWidget = StaticCastSharedPtr<SGraphEditor>(FindWidget(Tab->GetContent(), TEXT("SGraphEditor"))); }
                if (!Test.TestTrue(TEXT("The actual document tab contains a graph editor"), GraphWidget.IsValid())) { return; }
                FocusTarget = FindWidget(GraphWidget.ToSharedRef(), TEXT("SGraphPanel"));
            }
            else
            {
                SGraphEditor::FGraphEditorEvents Events;
                Events.OnSelectionChanged.BindSP(Editor.Get(), &NarrativeAssetEditorApp::OnGraphSelectionChanged);
                Events.OnFocused.BindSP(Editor.Get(), &NarrativeAssetEditorApp::OnGraphEditorFocused);
                GraphWidget = SNew(SGraphEditor).GraphToEdit(Graph).GraphEvents(Events).AdditionalCommands(Editor->GetCommandList());
            }
            Editor->SetWorkingGraphUI(GraphWidget);
            BaseNodes = Graph->Nodes.Num();
            for (int32 Index = 0; Index < 3; ++Index)
            {
                Steps.Add([this, Index]()
                {
                    FNewNodeAction Action(FText(), FText(), FText(), UNarrativeDialogueNode::StaticClass());
                    LastNode = CastChecked<UNarrativeDialogueNode>(
                        Action.PerformAction(Editor->GetWorkingGraph(), nullptr, FVector2D(Index * 200, 0)));
                    Test.TestEqual(TEXT("Each create action adds one node"), Editor->GetWorkingGraph()->Nodes.Num(), BaseNodes + Index + 1);
                });
            }
            for (int32 Index = 0; Index < 3; ++Index)
            {
                Steps.Add([this, Index]()
                {
                    Command(false);
                    Test.TestEqual(TEXT("One Undo removes exactly one node"), Editor->GetWorkingGraph()->Nodes.Num(), BaseNodes + 2 - Index);
                });
            }
            for (int32 Index = 0; Index < 3; ++Index)
            {
                Steps.Add([this, Index]()
                {
                    Command(true);
                    Test.TestEqual(TEXT("One Redo restores exactly one node"), Editor->GetWorkingGraph()->Nodes.Num(), BaseNodes + Index + 1);
                });
            }
            Steps.Add([this]() { Select(LastNode); });
            Steps.Add([this]() { EditText(TEXT("first")); });
            Steps.Add([this]() { Command(false); CheckText(TEXT("")); });
            Steps.Add([this]() { Command(true); CheckText(TEXT("first")); });
            Steps.Add([this]() { Select(LastNode); });
            Steps.Add([this]() { EditText(TEXT("second")); });
            Steps.Add([this]() { Command(false); CheckText(TEXT("first")); });
            Steps.Add([this]() { Command(false); CheckText(TEXT("")); });
            Steps.Add([this]() { Command(true); CheckText(TEXT("first")); });
            Steps.Add([this]() { Command(true); CheckText(TEXT("second")); });
            Steps.Add([this]() { Select(LastNode); });
            Steps.Add([this]()
            {
                Test.TestTrue(TEXT("Enabled handle is valid"), Enabled.IsValid() && Enabled->IsValidHandle());
                Test.TestTrue(TEXT("Enabled edit succeeds"), Enabled->SetValue(false) == FPropertyAccess::Success);
            });
            Steps.Add([this]()
            {
                Command(false);
                Test.TestTrue(TEXT("One Undo restores Enabled"), LastNode->GetNarrativeNodeInfo()->bEnabledInEditor);
            });
            Steps.Add([this]()
            {
                Command(true);
                Test.TestFalse(TEXT("One Redo restores Disabled"), LastNode->GetNarrativeNodeInfo()->bEnabledInEditor);
            });
            Steps.Add([this]()
            {
                FNewNodeAction Action(FText(), FText(), FText(), UNarrativePlayerOptionsNode::StaticClass());
                OptionNode = CastChecked<UNarrativePlayerOptionsNode>(Action.PerformAction(Editor->GetWorkingGraph(), nullptr, FVector2D(0, 300)));
                Select(OptionNode);
            });
            Steps.Add([this]() { Test.TestTrue(TEXT("Add option succeeds"), Options->AsArray()->AddItem() == FPropertyAccess::Success); });
            Steps.Add([this]() { Command(false); CheckOptions(1); });
            Steps.Add([this]() { Command(true); CheckOptions(2); });
            Steps.Add([this]() { Select(OptionNode); });
            Steps.Add([this]() { Test.TestTrue(TEXT("Remove option succeeds"), Options->AsArray()->DeleteItem(1) == FPropertyAccess::Success); });
            Steps.Add([this]() { Command(false); CheckOptions(2); });
            Steps.Add([this]() { Command(true); CheckOptions(1); });
            if (bRouteSlate)
            {
                // Replay the remote capture: repeat-marked presses are ignored, then a discrete press succeeds.
                Steps.Add([this]() { Command(false, true); CheckOptions(1); });
                Steps.Add([this]() { Command(false); CheckOptions(2); });
                Steps.Add([this]() { Command(true); CheckOptions(1); });
            }
        }

        virtual bool Update() override
        {
            if (Frame == GFrameCounter) { return false; }
            Frame = GFrameCounter;
            Editor->GetInspector()->Tick(FGeometry(), FPlatformTime::Seconds(), 0.01f);
            View->SetRootExpansionStates(true, true);
            View->Tick(FGeometry(), FPlatformTime::Seconds(), 0.01f);
            if (Wait-- > 0) { return false; }
            Wait = 2;
            if (Step == Steps.Num()) { return true; }
            if (bRouteSlate && Step == 0) { FocusGraph(); }
            const double Started = FPlatformTime::Seconds();
            Steps[Step++]();
            Test.AddInfo(FString::Printf(TEXT("Step=%d Undo=%d Queue=%d Top=%s DurationMs=%.2f"), Step,
                GEditor->Trans->GetUndoCount(), GEditor->Trans->GetQueueLength(),
                *GEditor->Trans->GetUndoContext().Title.ToString(), (FPlatformTime::Seconds() - Started) * 1000.0));
            return false;
        }

        ~FSequence()
        {
            View->UnregisterInstancedCustomPropertyLayout(UNarrativeDialogueNodeInfo::StaticClass());
            View->UnregisterInstancedCustomPropertyLayout(UNarrativePlayerOptionsNodeInfo::StaticClass());
            View->SetObject(nullptr);
            Editor->CloseWindow(EAssetEditorCloseReason::AssetUnloadingOrInvalid);
            GraphWidget.Reset();
            Editor.Reset();
        }

    private:
        void Select(UEdGraphNode* Node)
        {
            GraphWidget->ClearSelectionSet();
            GraphWidget->SetNodeSelection(Node, true);
            Editor->OnGraphEditorFocused(GraphWidget.ToSharedRef());
            if (bRouteSlate) { FocusGraph(); }
        }

        void FocusGraph()
        {
            Test.TestTrue(TEXT("The graph panel is present"), FocusTarget.IsValid());
            FSlateApplication::Get().SetKeyboardFocus(FocusTarget, EFocusCause::Mouse);
            Test.TestEqual(TEXT("The graph panel has keyboard focus"), FSlateApplication::Get().GetKeyboardFocusedWidget(), FocusTarget);
        }

        void Command(bool bRedo, bool bRepeat = false)
        {
            const int32 Before = GEditor->Trans->GetUndoCount();
            const FModifierKeysState Ctrl(false, false, true, false, false, false, false, false, false);
            const FKeyEvent Key(bRedo ? EKeys::Y : EKeys::Z, Ctrl, 0, bRepeat, 0, 0);
            bool bHandled = false;
            if (bRouteSlate)
            {
                const TSharedPtr<SWidget> Focused = FSlateApplication::Get().GetKeyboardFocusedWidget();
                Test.AddInfo(FString::Printf(TEXT("Shortcut focus=%s"), Focused ? *Focused->GetTypeAsString() : TEXT("None")));
                bHandled = FSlateApplication::Get().ProcessKeyDownEvent(Key);
                FSlateApplication::Get().ProcessKeyUpEvent(Key);
            }
            else
            {
                bHandled = Editor->GetCommandList()->ProcessCommandBindings(Key);
            }
            Test.TestEqual(TEXT("Only a discrete shortcut is handled"), bHandled, !bRepeat);
            Test.TestEqual(TEXT("One shortcut changes history by exactly one"),
                GEditor->Trans->GetUndoCount(), Before + (bRepeat ? 0 : (bRedo ? -1 : 1)));
        }

        void EditText(const TCHAR* Value)
        {
            Test.TestTrue(TEXT("Text handle remains editable"), Text.IsValid() && Text->IsValidHandle());
            if (Text.IsValid()) { Test.TestTrue(TEXT("Text edit succeeds"), Text->SetValue(FText::FromString(Value)) == FPropertyAccess::Success); }
        }

        void CheckText(const TCHAR* Value)
        {
            Test.TestEqual(TEXT("One command restores the previous visible text"),
                LastNode->GetNodeInfoAs<UNarrativeDialogueNodeInfo>()->DialogueLine.DialogueText.ToString(), FString(Value));
        }

        void CheckOptions(int32 Count)
        {
            Test.TestEqual(TEXT("One command restores option data"),
                OptionNode->GetNodeInfoAs<UNarrativePlayerOptionsNodeInfo>()->Options.Num(), Count);
            int32 Outputs = 0;
            for (const UEdGraphPin* Pin : OptionNode->Pins) { Outputs += Pin->Direction == EGPD_Output ? 1 : 0; }
            Test.TestEqual(TEXT("Restored pins agree with option data"), Outputs, Count);
        }

    private:
        FAutomationTestBase& Test;
        TStrongObjectPtr<UDialogueBlueprint> Blueprint;
        TSharedPtr<NarrativeAssetEditorApp> Editor;
        TSharedPtr<SGraphEditor> GraphWidget;
        TSharedPtr<IDetailsView> View;
        TSharedPtr<IPropertyHandle> Text;
        TSharedPtr<IPropertyHandle> Enabled;
        TSharedPtr<IPropertyHandle> Options;
        TArray<TFunction<void()>> Steps;
        UNarrativeDialogueNode* LastNode = nullptr;
        UNarrativePlayerOptionsNode* OptionNode = nullptr;
        uint64 Frame = MAX_uint64;
        int32 BaseNodes = 0;
        int32 Step = 0;
        int32 Wait = 2;
        bool bRouteSlate = false;
        TSharedPtr<SWidget> FocusTarget;
    };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeUndoHistoryTest, "IronicRPG.Narrative.Editor.UndoHistoryOneStep",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeUndoHistoryTest::RunTest(const FString&)
{
    FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<NarrativeUndoHistory::FSequence>(*this));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeShortcutRoutingTest, "IronicRPG.Narrative.Editor.UndoShortcutRouting",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeShortcutRoutingTest::RunTest(const FString&)
{
    FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<NarrativeUndoHistory::FSequence>(*this, true));
    return true;
}

#endif
