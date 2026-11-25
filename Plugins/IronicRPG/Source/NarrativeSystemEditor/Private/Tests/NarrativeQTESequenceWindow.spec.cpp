// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "NarrativeAsset.h"
#include "NarrativeGraphSchema.h"
#include "Blueprints/DialogueBlueprintGeneratedClass.h"
#include "Nodes/NarrativeQTENode.h"
#include "Nodes/NarrativeQTENodeInfo.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "LevelSequence.h"
#include "MovieScene.h"
#include "Widgets/Text/STextBlock.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

namespace QTEWindowEditorTests
{
 FString ReadText(const TSharedRef<SWidget>& Widget)
 {
  FString Text;
  if (Widget->GetType() == FName(TEXT("STextBlock"))) { Text = StaticCastSharedRef<STextBlock>(Widget)->GetText().ToString(); }
  auto* Children = Widget->GetChildren();
  for (int32 Index = 0; Index < Children->Num(); ++Index) { Text += ReadText(Children->GetChildAt(Index)); }
  return Text;
 }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQTESequenceWindowAuthoringTest, "IronicRPG.Narrative.QTE.SequenceWindow.Editor.AssetDropdownAndCompilation",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQTESequenceWindowAuthoringTest::RunTest(const FString&)
{
 const FName Name = MakeUniqueObjectName(GetTransientPackage(), UDialogueBlueprint::StaticClass(), TEXT("QTESequenceWindow"));
 TStrongObjectPtr<UDialogueBlueprint> BP(CastChecked<UDialogueBlueprint>(FKismetEditorUtilities::CreateBlueprint(
  UDialogue::StaticClass(), GetTransientPackage(), Name, BPTYPE_Normal, UDialogueBlueprint::StaticClass(),
  UDialogueBlueprintGeneratedClass::StaticClass(), TEXT("QTESequenceWindowTest"))));
 auto* Graph = FBlueprintEditorUtils::CreateNewGraph(BP.Get(), UDialogueBlueprint::DialogueGraphName,
  UEdGraph::StaticClass(), UNarrativeGraphSchema::StaticClass());
 FBlueprintEditorUtils::AddUbergraphPage(BP.Get(), Graph); Graph->GetSchema()->CreateDefaultNodesForGraph(*Graph);
 auto* Node = NewObject<UNarrativeQTENode>(Graph); Node->CreateNewGuid(); Node->AllocateDefaultPins(); Graph->AddNode(Node);
 auto* Info = Node->GetNodeInfoAs<UNarrativeQTENodeInfo>();
 TestEqual(TEXT("Old assets retain time limit default"), Info->WindowMode, ENarrativeQTEWindowMode::TimeLimit);
 FindFProperty<FStructProperty>(Info->GetClass(), TEXT("RequiredInputTag"))->ImportText_Direct(
  TEXT("(TagName=\"Test.Narrative.QTE.Expected\")"), &Info->RequiredInputTag, Info, PPF_None);
 Info->WindowMode = ENarrativeQTEWindowMode::SequenceMarks;
 Info->SequenceAsset = NewObject<ULevelSequence>(BP.Get()); Info->SequenceAsset->Initialize();
 auto* Scene = Info->SequenceAsset->GetMovieScene(); Scene->SetPlaybackRange(0, 48000);
 FMovieSceneMarkedFrame Start(FFrameNumber(12000)); Start.Label = TEXT("QTE_Start"); Scene->AddMarkedFrame(Start);
 FMovieSceneMarkedFrame End(FFrameNumber(36000)); End.Label = TEXT("QTE_End"); Scene->AddMarkedFrame(End);
 Info->StartMarkID = TEXT("QTE_Start"); Info->EndMarkID = TEXT("QTE_End");
 TestTrue(TEXT("Asset-specific start/end dropdown"), Info->GetMarkIDOptions().Contains(TEXT("QTE_Start")) &&
  Info->GetMarkIDOptions().Contains(TEXT("QTE_End")));
 const auto Visual = Node->CreateVisualWidget();
 TestTrue(TEXT("Sequence and both markers visible in summary"),
  QTEWindowEditorTests::ReadText(Visual.ToSharedRef()).Contains(TEXT("QTE_Start -> QTE_End")));
 Graph->Nodes[0]->Pins[0]->MakeLinkTo(Node->Pins[0]);
 FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(BP.Get()); FKismetEditorUtilities::CompileBlueprint(BP.Get());
 TestEqual(TEXT("Sequence window compiles"), BP->Status, BS_UpToDate);
 const auto* Runtime = CastChecked<UDialogueBlueprintGeneratedClass>(BP->GeneratedClass)->RuntimeGraph.Get();
 const auto* Exported = CastChecked<UNarrativeQTENodeInfo>(Runtime->EntryNode->OutputPins[0]->Connection->Parent->NodeInfo);
 TestEqual(TEXT("Asset selection exported"), Exported->SequenceAsset.Get(), Info->SequenceAsset.Get());
 TestEqual(TEXT("End marker exported"), Exported->EndMarkID, Info->EndMarkID);
 TStrongObjectPtr<ULevelSequence> Other(NewObject<ULevelSequence>()); Other->Initialize();
 FMovieSceneMarkedFrame OtherMark(FFrameNumber(0)); OtherMark.Label = TEXT("Other"); Other->GetMovieScene()->AddMarkedFrame(OtherMark);
 Info->SequenceAsset = Other.Get();
 TestFalse(TEXT("Changing source removes old asset's marks"), Info->GetMarkIDOptions().Contains(TEXT("QTE_Start")));
 TestTrue(TEXT("Changing source lists new marks"), Info->GetMarkIDOptions().Contains(TEXT("Other")));
 FString Diagnostic;
 TestFalse(TEXT("Stale selection is invalid instead of guessed"), Info->ValidateQTE(Diagnostic));
 return true;
}
#endif
