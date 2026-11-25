// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "UObject/UnrealType.h"
#include "NarrativeAsset.h"
#include "NarrativeGraphSchema.h"
#include "Blueprints/DialogueBlueprintGeneratedClass.h"
#include "NarrativeRuntimeGraph.h"
#include "Nodes/NarrativeStartGraphNode.h"
#include "Nodes/NarrativeQTENode.h"
#include "Nodes/NarrativeQTENodeInfo.h"
#include "Nodes/NarrativeFadeNode.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Editor.h"
#include "ScopedTransaction.h"
#include "PropertyEditorModule.h"
#include "IPropertyRowGenerator.h"
#include "IDetailTreeNode.h"
#include "PropertyHandle.h"
#include "UObject/StrongObjectPtr.h"



IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeQTEAuthoringTest, "IronicRPG.Narrative.QTE.Editor.CreationCompileAndUndo",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeQTEAuthoringTest::RunTest(const FString&)
{
 const FName Name = MakeUniqueObjectName(GetTransientPackage(), UDialogueBlueprint::StaticClass(), TEXT("QTEAuthoring"));
 TStrongObjectPtr<UDialogueBlueprint> BP(CastChecked<UDialogueBlueprint>(FKismetEditorUtilities::CreateBlueprint(
  UDialogue::StaticClass(), GetTransientPackage(), Name, BPTYPE_Normal, UDialogueBlueprint::StaticClass(),
  UDialogueBlueprintGeneratedClass::StaticClass(), TEXT("QTEAuthoringTest"))));
 auto* Graph = FBlueprintEditorUtils::CreateNewGraph(BP.Get(), UDialogueBlueprint::DialogueGraphName,
  UEdGraph::StaticClass(), UNarrativeGraphSchema::StaticClass());
 FBlueprintEditorUtils::AddUbergraphPage(BP.Get(), Graph);
 Graph->GetSchema()->CreateDefaultNodesForGraph(*Graph);
 auto* Start = CastChecked<UNarrativeStartGraphNode>(Graph->Nodes[0]);
 FGraphContextMenuBuilder Menu(Graph);
 Graph->GetSchema()->GetGraphContextActions(Menu);
 UNarrativeQTENode* Node = nullptr;
 for (int32 Index = 0; Index < Menu.GetNumActions(); ++Index)
 {
  const auto Action = StaticCastSharedPtr<FNewNodeAction>(Menu.GetSchemaAction(Index));
  if (Action->NodeClass != UNarrativeQTENode::StaticClass()) { continue; }
  TestEqual(TEXT("Presentation category"), Action->GetCategory().ToString(), FString(TEXT("Presentation Nodes")));
  Node = Cast<UNarrativeQTENode>(Action->PerformAction(Graph, nullptr, FVector2D(200, 0), true));
  break;
 }
 if (!TestNotNull(TEXT("Real context action creates QTE"), Node)) { return false; }
 TestEqual(TEXT("Input and two outputs"), Node->Pins.Num(), 3);
 TestEqual(TEXT("Output zero"), Node->Pins[1]->PinName, FName(TEXT("Success")));
 TestEqual(TEXT("Output one"), Node->Pins[2]->PinName, FName(TEXT("Failed")));
 auto* Info = Node->GetNodeInfoAs<UNarrativeQTENodeInfo>();
 TestTrue(TEXT("Valid NodeInfo"), Info != nullptr);
 TestEqual(TEXT("Keep current camera by default"), Info->CameraShot.Mode, EDialogueCameraMode::KeepCurrent);
 TestEqual(TEXT("Wrong input ignored by default"), Info->WrongInputPolicy, ENarrativeQTEWrongInputPolicy::Ignore);
 TestTrue(TEXT("Visual construction is safe"), Node->CreateVisualWidget().IsValid());
 {
  auto& PropertyEditor = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
  const auto Rows = PropertyEditor.CreatePropertyRowGenerator(FPropertyRowGeneratorArgs());
  Rows->SetObjects({ Info });
  TMap<FName, int32> Counts;
  const auto CountRows = [&Counts](const auto& Self, const TArray<TSharedRef<IDetailTreeNode>>& Nodes) -> void
  {
   for (const auto& Row : Nodes)
   {
    const auto Handle = Row->CreatePropertyHandle();
    if (Handle && Handle->GetProperty()) { ++Counts.FindOrAdd(Handle->GetProperty()->GetFName()); }
    TArray<TSharedRef<IDetailTreeNode>> Children;
    Row->GetChildren(Children);
    Self(Self, Children);
   }
  };
  CountRows(CountRows, Rows->GetRootTreeNodes());
  TestEqual(TEXT("Input wrapper is hidden"), Counts.FindRef(TEXT("Input")), 0);
  TestEqual(TEXT("One Input Mode editor"), Counts.FindRef(TEXT("InputMode")), 1);
  TestEqual(TEXT("One Required Input Tag editor"), Counts.FindRef(TEXT("RequiredInputTag")), 1);
  TestEqual(TEXT("One Wrong Input Policy editor"), Counts.FindRef(TEXT("WrongInputPolicy")), 1);
 }
 
 FindFProperty<FStructProperty>(Info->GetClass(), TEXT("RequiredInputTag"))->ImportText_Direct(
  TEXT("(TagName=\"Test.Narrative.QTE.Expected\")"), &Info->RequiredInputTag, Info, PPF_None);
 const FGameplayTag QTEAuthoringTag = Info->RequiredInputTag;
 Start->Pins[0]->MakeLinkTo(Node->Pins[0]);
 FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(BP.Get());
 FKismetEditorUtilities::CompileBlueprint(BP.Get());
 TestEqual(TEXT("Compiles"), BP->Status, BS_UpToDate);
 const auto* Runtime = CastChecked<UDialogueBlueprintGeneratedClass>(BP->GeneratedClass)->RuntimeGraph.Get();
 if (!TestNotNull(TEXT("Runtime graph"), Runtime)) { return false; }
 const auto* Exported = Runtime->EntryNode->OutputPins[0]->Connection->Parent;
 TestEqual(TEXT("Both runtime output pins"), Exported->OutputPins.Num(), 2);
 TestEqual(TEXT("Compiled input tag"), CastChecked<UNarrativeQTENodeInfo>(Exported->NodeInfo)->RequiredInputTag, QTEAuthoringTag);
 {
  FScopedTransaction Transaction(NSLOCTEXT("QTEAuthoring", "Edit", "Edit QTE time limit"));
  Info->Modify(); Info->TimeLimit = 7.f;
 }
 GEditor->UndoTransaction();
 TestEqual(TEXT("Single Undo restores time"), Info->TimeLimit, 2.f);
 GEditor->RedoTransaction();
 TestEqual(TEXT("Single Redo restores edit"), Info->TimeLimit, 7.f);
 TestEqual(TEXT("Existing assets default to Press"), Info->Input.InputMode, ETaggedInputChallengeMode::Press);
 for (auto Mode : { ETaggedInputChallengeMode::Mash, ETaggedInputChallengeMode::Hold })
 {
  Info->Input.InputMode = Mode; Info->Input.Mash.GainPerPress = 0.25; Info->Input.RequiredHoldTime = 0.75f;
  Info->Input.HoldReleasePolicy = ETaggedInputHoldReleasePolicy::Retain;
  FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(BP.Get()); FKismetEditorUtilities::CompileBlueprint(BP.Get());
  TestEqual(TEXT("Mode compiles"), BP->Status, BS_UpToDate);
  const auto* NewRuntime = CastChecked<UDialogueBlueprintGeneratedClass>(BP->GeneratedClass)->RuntimeGraph.Get();
  const auto* NewInfo = CastChecked<UNarrativeQTENodeInfo>(NewRuntime->EntryNode->OutputPins[0]->Connection->Parent->NodeInfo);
  TestEqual(TEXT("Mode exported"), NewInfo->Input.InputMode, Mode);
  TestEqual(TEXT("Mash count exported"), NewInfo->Input.Mash.GainPerPress, 0.25);
  TestEqual(TEXT("Hold policy exported"), NewInfo->Input.HoldReleasePolicy, ETaggedInputHoldReleasePolicy::Retain);
 }
 Info->Input.InputMode = ETaggedInputChallengeMode::Mash;
 Info->Input.Mash.InitialProgress = 0.35; Info->Input.Mash.GainPerPress = 0.17;
 Info->Input.Mash.bEnableOpposition = true; Info->Input.Mash.DecayInterval = 0.3; Info->Input.Mash.DecayAmount = 0.04;
 Info->Input.Mash.SuccessThreshold = 0.8; Info->Input.Mash.bSucceedOnThreshold = false; Info->Input.Mash.bFailOnZero = true;
 {
  FScopedTransaction Transaction(NSLOCTEXT("QTEAuthoring", "MashGain", "Edit Mash gain"));
  Info->Modify(); Info->Input.Mash.GainPerPress = 0.23;
 }
 GEditor->UndoTransaction(); TestEqual(TEXT("Undo gain"), Info->Input.Mash.GainPerPress, 0.17);
 GEditor->RedoTransaction(); TestEqual(TEXT("Redo gain"), Info->Input.Mash.GainPerPress, 0.23);
 FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(BP.Get()); FKismetEditorUtilities::CompileBlueprint(BP.Get());
 TestEqual(TEXT("Progress settings compile"), BP->Status, BS_UpToDate);
 const auto* ProgressGraph = CastChecked<UDialogueBlueprintGeneratedClass>(BP->GeneratedClass)->RuntimeGraph.Get();
 const auto* ProgressInfo = CastChecked<UNarrativeQTENodeInfo>(ProgressGraph->EntryNode->OutputPins[0]->Connection->Parent->NodeInfo);
 TestEqual(TEXT("Compiler duplication preserves gain"), ProgressInfo->Input.Mash.GainPerPress, 0.23);
 TestEqual(TEXT("Compiler preserves initial score"), ProgressInfo->Input.Mash.InitialProgress, 0.35);
 TestEqual(TEXT("Compiler preserves threshold"), ProgressInfo->Input.Mash.SuccessThreshold, 0.8);
 TestTrue(TEXT("Compiler preserves fail on zero"), ProgressInfo->Input.Mash.bFailOnZero);
 TestFalse(TEXT("Compiler preserves delayed success"), ProgressInfo->Input.Mash.bSucceedOnThreshold);
 Info->Input.Mash = FTaggedInputMashSettings();
 FString InputDiagnostic;
 Info->Input.InputMode = ETaggedInputChallengeMode::Hold; Info->Input.RequiredHoldTime = 0;
 TestFalse(TEXT("Invalid Hold rejected"), Info->ValidateQTE(InputDiagnostic));
 Info->Input.InputMode = ETaggedInputChallengeMode::Mash; Info->Input.Mash.GainPerPress = 0;
 TestFalse(TEXT("Invalid Mash rejected"), Info->ValidateQTE(InputDiagnostic));
 Info->Input = FTaggedInputChallengeSettings();
 TestEqual(TEXT("Legacy TimeLimit enum value"), uint8(ENarrativeQTEWindowMode::TimeLimit), uint8(0));
 TestEqual(TEXT("Legacy SequenceMarks enum value"), uint8(ENarrativeQTEWindowMode::SequenceMarks), uint8(1));
 {
  FScopedTransaction Transaction(NSLOCTEXT("QTEAuthoring", "EndMode", "Edit QTE end mode"));
  Info->Modify(); Info->WindowMode = ENarrativeQTEWindowMode::UntilResolved;
 }
 GEditor->UndoTransaction(); TestEqual(TEXT("Undo end mode"), Info->WindowMode, ENarrativeQTEWindowMode::TimeLimit);
 GEditor->RedoTransaction(); TestEqual(TEXT("Redo end mode"), Info->WindowMode, ENarrativeQTEWindowMode::UntilResolved);
 Info->TimeLimit = -1; Info->StartMarkID = TEXT("Ignored"); Info->EndMarkID = NAME_None;
 TestTrue(TEXT("Until Resolved ignores time and Marks"), Info->ValidateQTE(InputDiagnostic));
 FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(BP.Get()); FKismetEditorUtilities::CompileBlueprint(BP.Get());
 TestEqual(TEXT("Unbounded mode compiles"), BP->Status, BS_UpToDate);
 const auto* UnboundedRuntime = CastChecked<UDialogueBlueprintGeneratedClass>(BP->GeneratedClass)->RuntimeGraph.Get();
 const auto* UnboundedInfo = CastChecked<UNarrativeQTENodeInfo>(UnboundedRuntime->EntryNode->OutputPins[0]->Connection->Parent->NodeInfo);
 TestEqual(TEXT("End mode exported"), UnboundedInfo->WindowMode, ENarrativeQTEWindowMode::UntilResolved);
 TestTrue(TEXT("Unbounded node creates its summary"), Node->CreateVisualWidget().IsValid());
 Info->WindowMode = static_cast<ENarrativeQTEWindowMode>(255);
 TestFalse(TEXT("Unknown end mode rejected"), Info->ValidateQTE(InputDiagnostic));
 Info->WindowMode = ENarrativeQTEWindowMode::TimeLimit; Info->TimeLimit = 7;
 Info->CameraShot.Mode = EDialogueCameraMode::Actor;
 Info->CameraShot.Target = EDialogueCameraTarget::CurrentSpeaker;
 FString Diagnostic;
 TestFalse(TEXT("No implicit speaker on QTE"), Info->ValidateQTE(Diagnostic));
 Info->CameraShot.Mode = EDialogueCameraMode::KeepCurrent;
 Info->TimeLimit = 0;
 TestFalse(TEXT("Invalid deadline rejected"), Info->ValidateQTE(Diagnostic));
 Info->bEnabledInEditor = false;
 FKismetEditorUtilities::CompileBlueprint(BP.Get());
 TestEqual(TEXT("Disabled invalid QTE compiles for output-zero bypass"), BP->Status, BS_UpToDate);
 return true;
}
#endif
