// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "NarrativeAsset.h"
#include "NarrativeGraphSchema.h"
#include "Narrative/NarrativeNodeEvents.h"
#include "Blueprints/DialogueBlueprintGeneratedClass.h"
#include "Nodes/NarrativeQTENode.h"
#include "Nodes/NarrativeSetVariablesNode.h"
#include "Nodes/NarrativeSetCameraNode.h"
#include "Nodes/NarrativeSetCameraNodeInfo.h"
#include "Nodes/NarrativeInteractionModeNode.h"
#include "Nodes/NarrativeFadeNode.h"
#include "Nodes/NarrativeCutsceneNode.h"
#include "Nodes/NarrativeCutsceneNodeInfo.h"
#include "Nodes/NarrativeBranchNode.h"
#include "Nodes/NarrativePlayerOptionsNode.h"
#include "Nodes/NarrativeStartGraphNode.h"
#include "Nodes/NarrativeNodeKnot.h"
#include "K2Node_CustomEvent.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "EdGraphSchema_K2.h"
#include "Editor.h"
#include "ScopedTransaction.h"
#include "LevelSequence.h"
#include "MovieScene.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeNodeEventAuthoringTest, "IronicRPG.Narrative.NodeEvents.Editor.SharedBindingAndCompiledSignatures",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeNodeEventAuthoringTest::RunTest(const FString&)
{
 const FName Name = MakeUniqueObjectName(GetTransientPackage(), UDialogueBlueprint::StaticClass(), TEXT("NodeNotifications"));
 TStrongObjectPtr<UDialogueBlueprint> BP(CastChecked<UDialogueBlueprint>(FKismetEditorUtilities::CreateBlueprint(
  UDialogue::StaticClass(), GetTransientPackage(), Name, BPTYPE_Normal, UDialogueBlueprint::StaticClass(),
  UDialogueBlueprintGeneratedClass::StaticClass(), TEXT("NodeEventTest"))));
 auto* Graph = FBlueprintEditorUtils::CreateNewGraph(BP.Get(), UDialogueBlueprint::DialogueGraphName,
  UEdGraph::StaticClass(), UNarrativeGraphSchema::StaticClass());
 FBlueprintEditorUtils::AddUbergraphPage(BP.Get(), Graph);
 Graph->GetSchema()->CreateDefaultNodesForGraph(*Graph);
 TArray<TSubclassOf<UNarrativeGraphNodeBase>> Classes = { UNarrativeQTENode::StaticClass(), UNarrativeSetVariablesNode::StaticClass(),
  UNarrativeSetCameraNode::StaticClass(), UNarrativeInteractionModeNode::StaticClass(), UNarrativeFadeInNode::StaticClass(),
  UNarrativeFadeOutNode::StaticClass(), UNarrativeCutsceneNode::StaticClass() };
 TArray<UNarrativeGraphNodeBase*> Nodes;
 for (auto Class : Classes)
 {
  auto* Node = NewObject<UNarrativeGraphNodeBase>(Graph, Class);
  Node->CreateNewGuid(); Node->AllocateDefaultPins(); Graph->AddNode(Node); Nodes.Add(Node);
  auto* Info = Node->GetNarrativeNodeInfo();
  if (Node->IsA<UNarrativeQTENode>())
  {
   FindFProperty<FStructProperty>(Info->GetClass(), TEXT("RequiredInputTag"))->ImportText_Direct(
    TEXT("(TagName=\"Test.Narrative.QTE.Expected\")"), FindFProperty<FStructProperty>(Info->GetClass(), TEXT("RequiredInputTag"))
     ->ContainerPtrToValuePtr<void>(Info), Info, PPF_None);
  }
  if (auto* Camera = Cast<UNarrativeSetCameraNodeInfo>(Info))
  { Camera->CameraShot.Mode = EDialogueCameraMode::Actor; Camera->CameraShot.Target = EDialogueCameraTarget::Player; }
  if (auto* Sequence = Cast<UNarrativeCutsceneNodeInfo>(Info))
  {
   Sequence->Cutscene = NewObject<ULevelSequence>(BP.Get()); Sequence->Cutscene->Initialize();
   Sequence->Cutscene->GetMovieScene()->SetPlaybackRange(0, 24000);
  }
  TestEqual(TEXT("Uses shared event binding interface"), Node->GetCallableBindingType(), ECallableBindingType::CBT_Event);
  const FName BindingName = Node->CreateCallableBindingName();
  auto* Event = Node->CreateOrFocusCustomEvent(BindingName);
  if (!TestNotNull(TEXT("Existing common interface creates event"), Event)) { return false; }
  TestEqual(TEXT("Repeated bind focuses same event"), Node->CreateOrFocusCustomEvent(BindingName), Event);
  const auto* Expected = UNarrativeNodeEventSignatures::Find(Info);
  TestEqual(TEXT("Pins do not duplicate"), Event->UserDefinedPins.Num(), int32(Expected->NumParms));
  for (TFieldIterator<FProperty> It(Expected); It && It->HasAnyPropertyFlags(CPF_Parm); ++It)
  {
   const auto* Pin = Event->FindPin(It->GetFName());
   FEdGraphPinType Type; GetDefault<UEdGraphSchema_K2>()->ConvertPropertyToPinType(*It, Type);
   TestTrue(TEXT("Typed event output pin"), Pin && Pin->Direction == EGPD_Output && Pin->PinType == Type);
  }
 }
 UEdGraphNode* Previous = Graph->Nodes[0];
 for (auto* Node : Nodes)
 {
  auto** Output = Previous->Pins.FindByPredicate([](const UEdGraphPin* Pin) { return Pin->Direction == EGPD_Output; });
  (*Output)->MakeLinkTo(Node->Pins[0]); Previous = Node;
 }
 FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(BP.Get()); FKismetEditorUtilities::CompileBlueprint(BP.Get());
 TestEqual(TEXT("All notification events compile"), BP->Status, BS_UpToDate);
 for (auto* Node : Nodes)
 {
  const auto* Function = BP->GeneratedClass->FindFunctionByName(Node->GetNarrativeNodeInfo()->CallableBindingName);
  TestTrue(TEXT("Compiled signature matches runtime dispatch"),
   UNarrativeNodeEventSignatures::Matches(Function, UNarrativeNodeEventSignatures::Find(Node->GetNarrativeNodeInfo())));
 }
 auto* Branch = NewObject<UNarrativeBranchNode>(Graph); Branch->CreateNewGuid(); Branch->AllocateDefaultPins();
 auto* Options = NewObject<UNarrativePlayerOptionsNode>(Graph); Options->CreateNewGuid(); Options->AllocateDefaultPins();
 TestEqual(TEXT("Branch keeps predicate binding"), Branch->GetCallableBindingType(), ECallableBindingType::CBT_Function);
 TestEqual(TEXT("Options keeps predicate binding"), Options->GetCallableBindingType(), ECallableBindingType::CBT_Function);
 TestNull(TEXT("No Branch event signature"), UNarrativeNodeEventSignatures::Find(Branch->GetNarrativeNodeInfo()));
 TestNull(TEXT("No Options event signature"), UNarrativeNodeEventSignatures::Find(Options->GetNarrativeNodeInfo()));
 GEditor->GetEditorSubsystem<UAssetEditorSubsystem>()->CloseAllEditorsForAsset(BP.Get());
 return true;
}
#endif
