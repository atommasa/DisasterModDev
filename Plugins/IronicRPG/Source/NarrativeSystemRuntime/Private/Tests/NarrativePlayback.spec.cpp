// Copyright Ironic Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Tests/NarrativeRuntimeTestTypes.h"
#if WITH_EDITOR
#include "NarrativeSequenceTestBindings.h"
#endif
#include "NarrativeSequenceCallbacks.h"
#include "Containers/Ticker.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "NativeGameplayTags.h"
#include "Nodes/NarrativeDialogueNodeInfo.h"
#include "Nodes/NarrativeConditionalStartInfo.h"
#include "Nodes/NarrativeInteractionModeNodeInfo.h"
#include "Nodes/NarrativeSetCameraNodeInfo.h"
#include "Nodes/NarrativeMoveSpeakerNodeInfo.h"
#include "Nodes/NarrativeSetVariablesNodeInfo.h"
#include "Nodes/NarrativeCutsceneNodeInfo.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "EngineUtils.h"
#include "LevelSequence.h"
#include "LevelSequenceActor.h"
#include "LevelSequencePlayer.h"
#include "MovieScene.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/CoreRedirects.h"
#include "DialogueTrigger.h"
#include "CharacterSubsystem.h"
#include "Characters/CharacterAsset.h"
#include "Components/UIControlComponent.h"
#include "Controllers/RPGPlayerController.h"
#include "Controllers/RPGAIController.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/SphereComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Navigation/PathFollowingComponent.h"
#include "GameFramework/PlayerController.h"
#include "Engine/LocalPlayer.h"
#include "Engine/GameInstance.h"
#include "TimerManager.h"
#include "UObject/UObjectIterator.h"
#include "Narrative/NarrativeCameraDirector.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/RPGPlayerCameraManager.h"
#include "Tracks/MovieSceneCameraCutTrack.h"
#include "Sections/MovieSceneCameraCutSection.h"
#include "Narrative/DialogueSubsystem.h"
#include "SaveGame/RPGSaveGame.h"
#include "Settings/SaveSystemSettings.h"
#include "Kismet/GameplayStatics.h"

namespace NarrativeRuntimeTests
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(PresentationRadio, "Narrative.Test.Presentation.Radio");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(PresentationRadioChild, "Narrative.Test.Presentation.Radio.Child");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(PresentationMissing, "Narrative.Test.Presentation.Missing");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(CameraSceneA, "Narrative.Test.Camera.A");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(CameraSceneB, "Narrative.Test.Camera.B");

	struct FFixture
	{
		UNarrativeRuntimeTestDialogue* Defaults = GetMutableDefault<UNarrativeRuntimeTestDialogue>();
		TStrongObjectPtr<UNarrativeRuntimeGraph> PreviousGraph{ Defaults->TestGraph };
		TStrongObjectPtr<UNarrativeRuntimeGraph> Graph{ NewObject<UNarrativeRuntimeGraph>() };
		TStrongObjectPtr<UNarrativeSystemComponent> Component{ NewObject<UNarrativeSystemComponent>() };
		TStrongObjectPtr<UNarrativeRuntimeObserver> Observer{ NewObject<UNarrativeRuntimeObserver>() };

		FFixture()
		{
			Defaults->TestGraph = Graph.Get();
			Observer->Component = Component.Get();
			Component->OnDialogueEnded.AddDynamic(Observer.Get(), &UNarrativeRuntimeObserver::Ended);
			Component->OnLinePresented.AddDynamic(Observer.Get(), &UNarrativeRuntimeObserver::Line);
			Component->OnOptionsPresented.AddDynamic(Observer.Get(), &UNarrativeRuntimeObserver::Options);
			Graph->EntryNode = Node(nullptr);
		}

		~FFixture()
		{
			Component->StopDialogue();
			Defaults->TestGraph = PreviousGraph.Get();
			Defaults->bCancelOnStart = false;
		}

		UNarrativeRuntimeNode* Node(UNarrativeNodeInfo* Info, int32 Outputs = 1)
		{
			UNarrativeRuntimeNode* Result = NewObject<UNarrativeRuntimeNode>(Graph.Get());
			Result->NodeGuid = FGuid::NewGuid();
			Result->NodeInfo = Info;
			if (Info)
			{
				Info->Rename(nullptr, Result, REN_DontCreateRedirectors | REN_NonTransactional);
				Info->NodeGuid = Result->NodeGuid;
				Result->InputPin = NewObject<UNarrativeRuntimePin>(Result);
				Result->InputPin->Parent = Result;
			}
			for (int32 Index = 0; Index < Outputs; ++Index)
			{
				UNarrativeRuntimePin* Pin = NewObject<UNarrativeRuntimePin>(Result);
				Pin->Parent = Result;
				if (const UNarrativePlayerOptionsNodeInfo* Options = Cast<UNarrativePlayerOptionsNodeInfo>(Info))
				{
					Pin->OptionGuid = Options->Options[Index].OptionGuid;
				}
				if (Cast<UNarrativeBranchNodeInfo>(Info))
				{
					Pin->PinName = Index == 0 ? TEXT("True") : TEXT("False");
				}
				Result->OutputPins.Add(Pin);
			}
			Graph->Nodes.Add(Result);
			return Result;
		}

		UNarrativeRuntimeNode* Line(const TCHAR* Text)
		{
			auto* Info = NewObject<UNarrativeDialogueNodeInfo>();
			Info->DialogueLine.DialogueText = FText::FromString(Text);
			Info->CallableBindingName = TEXT("TestLineEvent");
			return Node(Info);
		}

		void Link(UNarrativeRuntimeNode* From, UNarrativeRuntimeNode* To, int32 Index = 0)
		{
			From->OutputPins[Index]->Connection = To->InputPin;
		}

		bool Begin()
		{
			const bool Accepted = Component->BeginDialogue(UNarrativeRuntimeTestDialogue::StaticClass());
			if (!Accepted)
			{
				UE_LOG(LogTemp, Display, TEXT("Narrative test request rejected: %s"), *Component->LastDiagnostic);
			}
			return Accepted;
		}
	};
}

using namespace NarrativeRuntimeTests;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativePresentationTest, "IronicRPG.Narrative.Runtime.PresentationTagAndWidgetClass",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativePresentationTest::RunTest(const FString&)
{
	const FString ComponentPath = TEXT("/Script/NarrativeSystemRuntime.NarrativeSystemComponent.");
	for (const TPair<FString, FString>& Names : { TPair<FString, FString>(TEXT("UIWidgetClass"), TEXT("DefaultDialogueWidgetClass")),
		TPair<FString, FString>(TEXT("SpecializedUIWidgetClasses"), TEXT("DialogueWidgetClassOverrides")) })
	{
		const FCoreRedirectObjectName OldName(ComponentPath + Names.Key);
		const FCoreRedirectObjectName NewName = FCoreRedirects::GetRedirectedName(ECoreRedirectFlags::Type_Property, OldName);
		const FCoreRedirectObjectName ExpectedName(ComponentPath + Names.Value);
		TestEqual(TEXT("Legacy widget property resolves to its dialogue name"), NewName.ToString(), ExpectedName.ToString());
	}
	const FCoreRedirectObjectName OldFunction(ComponentPath + TEXT("ResolveUIWidgetClass"));
	const FCoreRedirectObjectName NewFunction = FCoreRedirects::GetRedirectedName(ECoreRedirectFlags::Type_Function, OldFunction);
	const FCoreRedirectObjectName ExpectedFunction(ComponentPath + TEXT("ResolveDialogueWidgetClass"));
	TestEqual(TEXT("Legacy Blueprint function resolves to its dialogue name"), NewFunction.ToString(), ExpectedFunction.ToString());
	FFixture F;
	TestNull(TEXT("Unconfigured UI remains optional"), F.Component->ResolveDialogueWidgetClass(FGameplayTag()).Get());
	F.Component->DefaultDialogueWidgetClass = UNarrativeRuntimeDefaultWidget::StaticClass();
	F.Component->DialogueWidgetClassOverrides.Add(PresentationRadio, UNarrativeRuntimeSpecialWidget::StaticClass());
	F.Component->DialogueWidgetClassOverrides.Add(PresentationMissing, nullptr);
	F.Component->DialogueWidgetClassOverrides.Add(FGameplayTag(), UNarrativeRuntimeSpecialWidget::StaticClass());
	TestEqual(TEXT("Empty tag uses default"), F.Component->ResolveDialogueWidgetClass(FGameplayTag()).Get(), UNarrativeRuntimeDefaultWidget::StaticClass());
	TestEqual(TEXT("Exact override"), F.Component->ResolveDialogueWidgetClass(PresentationRadio).Get(), UNarrativeRuntimeSpecialWidget::StaticClass());
	TestEqual(TEXT("Child tag does not match parent"), F.Component->ResolveDialogueWidgetClass(PresentationRadioChild).Get(), UNarrativeRuntimeDefaultWidget::StaticClass());
	TestEqual(TEXT("Empty override uses default"), F.Component->ResolveDialogueWidgetClass(PresentationMissing).Get(), UNarrativeRuntimeDefaultWidget::StaticClass());
	F.Component->DialogueWidgetClassOverrides.Add(PresentationMissing, UWidgetBase::StaticClass());
	TestEqual(TEXT("Abstract override uses default"), F.Component->ResolveDialogueWidgetClass(PresentationMissing).Get(), UNarrativeRuntimeDefaultWidget::StaticClass());
	F.Component->DefaultDialogueWidgetClass = UWidgetBase::StaticClass();
	TestNull(TEXT("Abstract default is not a usable widget"), F.Component->ResolveDialogueWidgetClass(FGameplayTag()).Get());
	F.Component->DefaultDialogueWidgetClass = UNarrativeRuntimeDefaultWidget::StaticClass();
	auto* Line = F.Line(TEXT("Choose"));
	CastChecked<UNarrativeDialogueNodeInfo>(Line->NodeInfo)->PresentationTag = PresentationRadio;
	auto* Info = NewObject<UNarrativePlayerOptionsNodeInfo>();
	Info->PresentationTag = PresentationRadioChild;
	Info->Options.AddDefaulted();
	auto* Options = F.Node(Info);
	F.Link(F.Graph->EntryNode, Line);
	F.Link(Line, Options);
	TestTrue(TEXT("Accepted"), F.Begin());
	TestEqual(TEXT("Line event carries node tag"), F.Observer->LastLineTag, PresentationRadio.GetTag());
	TestEqual(TEXT("Line query carries node tag"), F.Component->GetCurrentPresentationTag(), PresentationRadio.GetTag());
	TestTrue(TEXT("Advance into options"), F.Component->AdvanceDialogue());
	TestEqual(TEXT("Options event carries its own tag"), F.Observer->LastOptionsTag, PresentationRadioChild.GetTag());
	TestEqual(TEXT("Options query carries node tag"), F.Component->GetCurrentPresentationTag(), PresentationRadioChild.GetTag());
	TestTrue(TEXT("Refresh options"), F.Component->RefreshOptions());
	TestEqual(TEXT("Refresh notifies presenter"), F.Observer->OptionsCount, 2);
	TestEqual(TEXT("Refresh retains tag"), F.Observer->LastOptionsTag, PresentationRadioChild.GetTag());
	TestTrue(TEXT("Select and finish"), F.Component->SelectOption(Info->Options[0].OptionGuid));
	TestFalse(TEXT("Finished request has no presentation tag"), F.Component->GetCurrentPresentationTag().IsValid());
	TestTrue(TEXT("Start a fresh request"), F.Begin());
	F.Component->StopDialogue();
	TestFalse(TEXT("Cancelled request has no presentation tag"), F.Component->GetCurrentPresentationTag().IsValid());

	TGuardValue<EDialogueInteractionMode> FreeMode(F.Defaults->DefaultInteractionMode, EDialogueInteractionMode::FreeMovement);
	F.Link(Options, F.Line(TEXT("Resume")));
	TestTrue(TEXT("FreeMovement presentation starts"), F.Begin());
	TestNull(TEXT("Missing FreeMovement settings never use Focused UI"), F.Component->ResolveDialogueWidgetClass(PresentationRadio).Get());
	F.Component->DefaultFreeMovementDialogueWidgetClass = UNarrativeRuntimeFreeWidget::StaticClass();
	F.Component->FreeMovementDialogueWidgetClassOverrides.Add(PresentationRadio, UNarrativeRuntimeDefaultWidget::StaticClass());
	F.Component->FreeMovementDialogueWidgetClassOverrides.Add(FGameplayTag(), UNarrativeRuntimeDefaultWidget::StaticClass());
	TestEqual(TEXT("FreeMovement ignores empty override keys"), F.Component->ResolveDialogueWidgetClass(FGameplayTag()).Get(),
		UNarrativeRuntimeFreeWidget::StaticClass());
	TestEqual(TEXT("Same tag selects its FreeMovement override"), F.Component->ResolveDialogueWidgetClass(PresentationRadio).Get(),
		UNarrativeRuntimeDefaultWidget::StaticClass());
	TestEqual(TEXT("FreeMovement child tag does not inherit its parent override"), F.Component->ResolveDialogueWidgetClass(PresentationRadioChild).Get(),
		UNarrativeRuntimeFreeWidget::StaticClass());
	F.Component->FreeMovementDialogueWidgetClassOverrides.Add(PresentationMissing, nullptr);
	TestEqual(TEXT("Null FreeMovement override uses its own default"), F.Component->ResolveDialogueWidgetClass(PresentationMissing).Get(),
		UNarrativeRuntimeFreeWidget::StaticClass());
	F.Component->FreeMovementDialogueWidgetClassOverrides.Add(PresentationMissing, UUserWidget::StaticClass());
	TestEqual(TEXT("Abstract FreeMovement override uses its own default"), F.Component->ResolveDialogueWidgetClass(PresentationMissing).Get(),
		UNarrativeRuntimeFreeWidget::StaticClass());
	F.Component->DefaultFreeMovementDialogueWidgetClass = UUserWidget::StaticClass();
	TestNull(TEXT("Abstract FreeMovement default is not usable"), F.Component->ResolveDialogueWidgetClass(PresentationMissing).Get());
	TestEqual(TEXT("A valid FreeMovement override does not require a default"), F.Component->ResolveDialogueWidgetClass(PresentationRadio).Get(),
		UNarrativeRuntimeDefaultWidget::StaticClass());
	F.Component->DefaultFreeMovementDialogueWidgetClass = UNarrativeRuntimeFreeWidget::StaticClass();
	const int64 Token = F.Component->GetLinePresentationToken();
	const int32 PresentedLines = F.Observer->LineCount;
	F.Component->SetInteractionMode(EDialogueInteractionMode::Focused);
	TestEqual(TEXT("Switching mode resolves the Focused override"), F.Component->ResolveDialogueWidgetClass(PresentationRadio).Get(),
		UNarrativeRuntimeSpecialWidget::StaticClass());
	F.Component->SetInteractionMode(EDialogueInteractionMode::FreeMovement);
	TestEqual(TEXT("Switching back resolves the FreeMovement override"), F.Component->ResolveDialogueWidgetClass(PresentationRadio).Get(),
		UNarrativeRuntimeDefaultWidget::StaticClass());
	TestEqual(TEXT("UI resolution does not restart line presentation"), F.Observer->LineCount, PresentedLines);
	TestEqual(TEXT("Mode changes preserve the line presentation token"), F.Component->GetLinePresentationToken(), Token);
	TestTrue(TEXT("FreeMovement enters options"), F.Component->AdvanceDialogue());
	TestEqual(TEXT("Temporary option focus uses Focused default"),
		F.Component->ResolveDialogueWidgetClass(F.Component->GetCurrentPresentationTag()).Get(),
		UNarrativeRuntimeDefaultWidget::StaticClass());
	TestTrue(TEXT("Option selection resumes the dialogue"), F.Component->SelectOption(Info->Options[0].OptionGuid));
	TestEqual(TEXT("After options the FreeMovement default is restored"), F.Component->ResolveDialogueWidgetClass(FGameplayTag()).Get(),
		UNarrativeRuntimeFreeWidget::StaticClass());
	F.Component->StopDialogue();
	TestEqual(TEXT("Finished session returns to Focused configuration"), F.Component->ResolveDialogueWidgetClass(FGameplayTag()).Get(),
		UNarrativeRuntimeDefaultWidget::StaticClass());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeLineTest, "IronicRPG.Narrative.Runtime.DialogueAndSessionIsolation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeLineTest::RunTest(const FString&)
{
	FFixture F;
	F.Link(F.Graph->EntryNode, F.Line(TEXT("Score {score}")));
	TestTrue(TEXT("Accepted"), F.Begin());
	TestFalse(TEXT("Busy request is rejected"), F.Begin());
	auto* Session = Cast<UNarrativeRuntimeTestDialogue>(F.Component->GetActiveDialogue());
	if (!TestNotNull(TEXT("Active session"), Session)) { return false; }
	TestNotEqual(TEXT("Instance differs from CDO"), Session, F.Defaults);
	TestEqual(TEXT("Formatted line"), F.Component->GetCurrentLine().DialogueText.ToString(), FString(TEXT("Score 7")));
	TestEqual(TEXT("Start event on the Dialogue instance"), Session->Events.Num(), 1);
	TestTrue(TEXT("Advance"), F.Component->AdvanceDialogue());
	TestEqual(TEXT("Start commit finish"), Session->Events.Num(), 3);
	TestEqual(TEXT("Exactly one completion"), F.Observer->EndCount, 1);
	TestEqual(TEXT("Completed"), F.Observer->LastReason, ENarrativeEndReason::Completed);
	TestFalse(TEXT("Advance after finish"), F.Component->AdvanceDialogue());
	TestTrue(TEXT("New session"), F.Begin());
	TestTrue(TEXT("Fresh state"), F.Component->GetActiveDialogue() != Session);
	TestEqual(TEXT("CDO unchanged"), F.Defaults->Events.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeBranchVariablesTest, "IronicRPG.Narrative.Runtime.SetVariablesAndFunctionBranch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeBranchVariablesTest::RunTest(const FString&)
{
	FFixture F;
	auto* Set = NewObject<UNarrativeSetVariablesNodeInfo>();
	FNarrativeVariableAssignment Assignment;
	Assignment.VariableName = TEXT("Score");
	Assignment.Value.AddProperty(TEXT("Value"), EPropertyBagPropertyType::Int32);
	Assignment.Value.SetValueInt32(TEXT("Value"), 42);
	Set->VariableAssignments.Add(Assignment);
	auto* SetNode = F.Node(Set);
	auto* Branch = NewObject<UNarrativeBranchNodeInfo>();
	Branch->ImplementationType = EConditionImplementationType::CIT_ConditionFunction;
	Branch->CallableBindingName = TEXT("TestBranch");
	auto* BranchNode = F.Node(Branch, 2);
	F.Link(F.Graph->EntryNode, SetNode);
	F.Link(SetNode, BranchNode);
	F.Link(BranchNode, F.Line(TEXT("yes")), 0);
	F.Link(BranchNode, F.Line(TEXT("no")), 1);
	TestTrue(TEXT("Accepted"), F.Begin());
	TestEqual(TEXT("True branch"), F.Component->GetCurrentLine().DialogueText.ToString(), FString(TEXT("yes")));
	TestEqual(TEXT("Instance variable changed"), CastChecked<UNarrativeRuntimeTestDialogue>(F.Component->GetActiveDialogue())->Score, 42);
	TestEqual(TEXT("CDO unchanged"), F.Defaults->Score, 7);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeConditionTest, "IronicRPG.Narrative.Runtime.ConditionContextAndInverse",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeConditionTest::RunTest(const FString&)
{
	FFixture F;
	auto* Info = NewObject<UNarrativeBranchNodeInfo>();
	Info->Condition = NewObject<UNarrativeRuntimeTrueCondition>(Info);
	Info->bInverse = true;
	auto* Branch = F.Node(Info, 2);
	F.Link(F.Graph->EntryNode, Branch);
	F.Link(Branch, F.Line(TEXT("wrong")), 0);
	F.Link(Branch, F.Line(TEXT("inverse")), 1);
	TestTrue(TEXT("Accepted"), F.Begin());
	TestEqual(TEXT("Session-aware condition inverted"), F.Component->GetCurrentLine().DialogueText.ToString(), FString(TEXT("inverse")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeOptionsTest, "IronicRPG.Narrative.Runtime.OptionIdentityTrackingAndRevalidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeOptionsTest::RunTest(const FString&)
{
	FFixture F;
	auto* Info = NewObject<UNarrativePlayerOptionsNodeInfo>();
	Info->Options.SetNum(2);
	Info->Options[0].bTrackSelected = true;
	Info->Options[0].SelectedDisplayPolicy = EOptionSelectedDisplayPolicy::Hide;
	Info->CallableBindingName = TEXT("TestOption");
	auto* Options = F.Node(Info, 2);
	F.Link(F.Graph->EntryNode, Options);
	F.Link(Options, Options, 0);
	F.Link(Options, F.Line(TEXT("exit")), 1);
	TestTrue(TEXT("Accepted"), F.Begin());
	TestEqual(TEXT("Two options"), F.Component->GetCurrentOptions().Num(), 2);
	TestFalse(TEXT("Unknown option rejected"), F.Component->SelectOption(FGuid::NewGuid()));
	TestFalse(TEXT("Cannot advance past an options node"), F.Component->AdvanceDialogue());
	auto* Session = Cast<UNarrativeRuntimeTestDialogue>(F.Component->GetActiveDialogue());
	if (!TestNotNull(TEXT("Active session"), Session)) { return false; }
	Session->bAllowFirst = false;
	TestFalse(TEXT("Predicate revalidated at commit"), F.Component->SelectOption(Info->Options[0].OptionGuid));
	TestFalse(TEXT("View refreshed as disabled"), F.Component->GetCurrentOptions()[0].bSelectable);
	Session->bAllowFirst = true;
	TestTrue(TEXT("Refresh after an external condition change"), F.Component->RefreshOptions());
	TestTrue(TEXT("Option enabled again"), F.Component->GetCurrentOptions()[0].bSelectable);
	TestTrue(TEXT("Commit first option"), F.Component->SelectOption(Info->Options[0].OptionGuid));
	TestEqual(TEXT("Selected option hidden on revisit"), F.Component->GetCurrentOptions().Num(), 1);
	TestTrue(TEXT("Commit exit"), F.Component->SelectOption(Info->Options[1].OptionGuid));
	TestEqual(TEXT("Correct edge"), F.Component->GetCurrentLine().DialogueText.ToString(), FString(TEXT("exit")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeCopiedOptionsTest, "IronicRPG.Narrative.Runtime.CopiedOptionsHaveIndependentHistory",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeCopiedOptionsTest::RunTest(const FString&)
{
	FFixture F;
	auto* FirstInfo = NewObject<UNarrativePlayerOptionsNodeInfo>();
	FirstInfo->Options.AddDefaulted();
	FirstInfo->Options[0].bTrackSelected = true;
	FirstInfo->Options[0].SelectedDisplayPolicy = EOptionSelectedDisplayPolicy::Hide;
	auto* SecondInfo = DuplicateObject<UNarrativePlayerOptionsNodeInfo>(FirstInfo, GetTransientPackage());
	auto* First = F.Node(FirstInfo);
	auto* Second = F.Node(SecondInfo);
	F.Link(F.Graph->EntryNode, First);
	F.Link(First, Second);
	TestTrue(TEXT("Copied option ids across different nodes are valid"), F.Begin());
	TestTrue(TEXT("Select first node"), F.Component->SelectOption(FirstInfo->Options[0].OptionGuid));
	TestEqual(TEXT("Copied node has its own selected history"), F.Component->GetCurrentOptions().Num(), 1);
	TestTrue(TEXT("Select copied node"), F.Component->SelectOption(SecondInfo->Options[0].OptionGuid));
	TestEqual(TEXT("Completed"), F.Observer->LastReason, ENarrativeEndReason::Completed);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeReentrancyTest, "IronicRPG.Narrative.Runtime.ReentrantAdvanceAndCancellation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeReentrancyTest::RunTest(const FString&)
{
	FFixture F;
	auto* First = F.Line(TEXT("one"));
	F.Link(F.Graph->EntryNode, First);
	F.Link(First, F.Line(TEXT("two")));
	F.Observer->bAdvanceInCallback = true;
	TestTrue(TEXT("Accepted"), F.Begin());
	TestEqual(TEXT("Iterative synchronous advance"), F.Observer->LineCount, 2);
	TestEqual(TEXT("Exactly once"), F.Observer->EndCount, 1);
	F.Defaults->bCancelOnStart = true;
	TestTrue(TEXT("Accepted cancellation"), F.Begin());
	F.Component->StopDialogue();
	TestEqual(TEXT("No extra terminal notification"), F.Observer->EndCount, 2);
	TestEqual(TEXT("Cancelled"), F.Observer->LastReason, ENarrativeEndReason::Cancelled);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeFailureTest, "IronicRPG.Narrative.Runtime.FailureAndImmediateLoopGuard",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeFailureTest::RunTest(const FString&)
{
	FFixture F;
	auto* Info = NewObject<UNarrativeBranchNodeInfo>();
	Info->ImplementationType = EConditionImplementationType::CIT_ConditionFunction;
	Info->CallableBindingName = TEXT("MissingPredicate");
	auto* Branch = F.Node(Info, 2);
	F.Link(F.Graph->EntryNode, Branch);
	TestTrue(TEXT("Accepted then failed"), F.Begin());
	TestEqual(TEXT("Missing predicate fails"), F.Observer->LastReason, ENarrativeEndReason::Failed);
	Info->CallableBindingName = TEXT("TestBranch");
	F.Link(Branch, Branch, 1);
	TestTrue(TEXT("Loop accepted"), F.Begin());
	TestFalse(TEXT("Loop stopped"), F.Component->IsDialogueActive());
	TestTrue(TEXT("Loop diagnostic"), F.Component->LastDiagnostic.Contains(TEXT("1024")));
	Branch->OutputPins[0]->Connection = NewObject<UNarrativeRuntimePin>();
	TestFalse(TEXT("Malformed edge rejected"), F.Begin());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeAtomicVariablesTest, "IronicRPG.Narrative.Runtime.VariableAssignmentPreflight",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeAtomicVariablesTest::RunTest(const FString&)
{
	TStrongObjectPtr<UNarrativeRuntimeTestDialogue> Instance(NewObject<UNarrativeRuntimeTestDialogue>());
	auto* Set = NewObject<UNarrativeSetVariablesNodeInfo>();
	FNarrativeVariableAssignment Good;
	Good.VariableName = TEXT("Score");
	Good.Value.AddProperty(TEXT("Value"), EPropertyBagPropertyType::Int32);
	Good.Value.SetValueInt32(TEXT("Value"), 42);
	Set->VariableAssignments.Add(Good);
	FNarrativeVariableAssignment Bad = Good;
	Bad.VariableName = TEXT("Unknown");
	Set->VariableAssignments.Add(Bad);
	TestFalse(TEXT("Invalid assignment rejected"), Set->ApplyVariablesToObject(Instance.Get()));
	TestEqual(TEXT("No partial changes"), Instance->Score, 7);
	TestFalse(TEXT("Cannot write CDO"), Set->ApplyVariablesToObject(GetMutableDefault<UNarrativeRuntimeTestDialogue>()));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeCutsceneTest, "IronicRPG.Narrative.Runtime.CutsceneWaitFinishAndCancel",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeCutsceneTest::RunTest(const FString&)
{
	FFixture F;
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
	AActor* Owner = World->SpawnActor<AActor>();
	F.Component->Rename(nullptr, Owner, REN_DontCreateRedirectors | REN_NonTransactional);
	F.Component->RegisterComponent();
	World->SetBegunPlay(true);
	Owner->DispatchBeginPlay();
	auto* Info = NewObject<UNarrativeCutsceneNodeInfo>();
	Info->Cutscene = NewObject<ULevelSequence>(F.Graph.Get());
	Info->Cutscene->Initialize();
	Info->Cutscene->GetMovieScene()->SetTickResolutionDirectly(FFrameRate(24, 1));
	Info->Cutscene->GetMovieScene()->SetPlaybackRange(0, 24);
	auto* Cutscene = F.Node(Info);
	F.Link(F.Graph->EntryNode, Cutscene);
	F.Link(Cutscene, F.Line(TEXT("after cutscene")));
	TestTrue(TEXT("Accepted"), F.Begin());
	TestEqual(TEXT("Waits"), F.Component->GetPlaybackState(), ENarrativePlaybackState::PlayingCutscene);
	TestFalse(TEXT("Advance cannot skip cutscene"), F.Component->AdvanceDialogue());
	TStrongObjectPtr<ULevelSequencePlayer> NaturalPlayer;
	for (TActorIterator<ALevelSequenceActor> It(World); It; ++It)
	{
		if (IsValid(*It) && !It->IsActorBeingDestroyed()) { NaturalPlayer.Reset(It->GetSequencePlayer()); }
	}
	// Drive the real player synchronously; repeated world ticks in one engine frame
	// do not guarantee that the sequence tick manager evaluates each simulated step.
	for (int32 Index = 0; Index < 30 && NaturalPlayer.IsValid() && F.Component->GetPlaybackState() == ENarrativePlaybackState::PlayingCutscene; ++Index)
	{
		NaturalPlayer->Update(0.1f);
	}
	TestEqual(TEXT("Natural finish follows output"), F.Component->GetCurrentLine().DialogueText.ToString(), FString(TEXT("after cutscene")));
	FTSTicker::GetCoreTicker().Tick(0.0f);
	TestEqual(TEXT("Natural OnStop cannot cancel the next node"), F.Component->GetPlaybackState(), ENarrativePlaybackState::WaitingForAdvance);
	F.Component->StopDialogue();
	TestTrue(TEXT("Restart"), F.Begin());
	TStrongObjectPtr<UNarrativeSequenceCallbacks> OldCallbacks;
	for (TObjectIterator<UNarrativeSequenceCallbacks> It; It; ++It)
	{
		if (It->GetOuter() == F.Component.Get() && (!OldCallbacks.IsValid() || It->Request > OldCallbacks->Request))
		{
			OldCallbacks.Reset(*It);
		}
	}
	F.Component->StopDialogue();
	TestEqual(TEXT("Cancelled"), F.Observer->LastReason, ENarrativeEndReason::Cancelled);
	TestTrue(TEXT("New cutscene request"), F.Begin());
	if (TestNotNull(TEXT("Previous callback receiver"), OldCallbacks.Get()))
	{
		OldCallbacks->Finished();
		OldCallbacks->Stopped();
		FTSTicker::GetCoreTicker().Tick(0.0f);
		TestEqual(TEXT("Stale callbacks cannot change the new request"), F.Component->GetPlaybackState(), ENarrativePlaybackState::PlayingCutscene);
	}
	for (TActorIterator<ALevelSequenceActor> It(World); It; ++It)
	{
		if (IsValid(*It) && !It->IsActorBeingDestroyed()) { It->GetSequencePlayer()->Stop(); }
	}
	FTSTicker::GetCoreTicker().Tick(0.0f);
	TestFalse(TEXT("External stop ends the request"), F.Component->IsDialogueActive());
	TestEqual(TEXT("External stop is cancellation"), F.Observer->LastReason, ENarrativeEndReason::Cancelled);
	TestTrue(TEXT("Start before EndPlay"), F.Begin());
	const int32 BeforeEndPlay = F.Observer->EndCount;
	F.Component->DestroyComponent();
	TestEqual(TEXT("EndPlay settles once"), F.Observer->EndCount, BeforeEndPlay + 1);
	TestFalse(TEXT("EndPlay prevents another request"), F.Begin());
	int32 Players = 0;
	for (TActorIterator<ALevelSequenceActor> It(World); It; ++It)
	{
		if (IsValid(*It) && !It->IsActorBeingDestroyed()) { ++Players; }
	}
	TestEqual(TEXT("Own sequence actors cleaned up"), Players, 0);
	World->SetBegunPlay(false);
	World->DestroyWorld(false);
	GEngine->DestroyWorldContext(World);
	return true;
}

namespace NarrativeRuntimeTests
{
	struct FOverlapFixture
	{
		FFixture Playback;
		TStrongObjectPtr<ULocalPlayer> LocalPlayer{ NewObject<ULocalPlayer>(GEngine) };
		UWorld* World;
		APlayerController* Controller;
		APawn* Pawn;
		ADialogueTrigger* Trigger;

		explicit FOverlapFixture(TSubclassOf<APlayerController> ControllerClass = APlayerController::StaticClass())
		{
			const auto Values = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(true)
				.CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).CreateFXSystem(false);
			World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
			GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
			Controller = World->SpawnActor<APlayerController>(ControllerClass);
			Playback.Component.Reset(NewObject<UNarrativeSystemComponent>(Controller));
			Controller->AddInstanceComponent(Playback.Component.Get());
			Playback.Component->RegisterComponent();
			Playback.Observer->Component = Playback.Component.Get();
			Playback.Component->OnLinePresented.AddDynamic(Playback.Observer.Get(), &UNarrativeRuntimeObserver::Line);
			Playback.Component->OnDialogueEnded.AddDynamic(Playback.Observer.Get(), &UNarrativeRuntimeObserver::Ended);
			Playback.Link(Playback.Graph->EntryNode, Playback.Line(TEXT("Entered trigger")));
			Pawn = CreatePawn();
			Trigger = World->SpawnActor<ADialogueTrigger>();
			Trigger->DialogueClass = UNarrativeRuntimeTestDialogue::StaticClass();
			World->InitializeActorsForPlay(FURL());
			World->SetBegunPlay(true);
			Controller->DispatchBeginPlay();
			Controller->Player = LocalPlayer.Get();
			Controller->Possess(Pawn);
			Pawn->DispatchBeginPlay();
			Trigger->DispatchBeginPlay();
		}

		APawn* CreatePawn()
		{
			APawn* Result = World->SpawnActor<APawn>();
			auto* Capsule = NewObject<UCapsuleComponent>(Result);
			Result->AddInstanceComponent(Capsule);
			Capsule->InitCapsuleSize(34.0f, 88.0f);
			Capsule->SetCollisionObjectType(ECC_Pawn);
			Capsule->SetCollisionResponseToAllChannels(ECR_Overlap);
			Capsule->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
			Capsule->SetGenerateOverlapEvents(true);
			Result->SetRootComponent(Capsule);
			Capsule->RegisterComponent();
			Result->SetActorLocation(FVector(-1000, 0, 0));
			return Result;
		}

		void Move(APawn* Actor, bool bInside)
		{
			World->Tick(LEVELTICK_All, 1.0f / 60.0f);
			Actor->SetActorLocation(bInside ? FVector::ZeroVector : FVector(-1000, 0, 0), false, nullptr, ETeleportType::TeleportPhysics);
		}

		void AddOverlappingPrimitive()
		{
			auto* Sphere = NewObject<USphereComponent>(Pawn);
			Pawn->AddInstanceComponent(Sphere);
			Sphere->InitSphereRadius(20.0f);
			Sphere->SetupAttachment(Pawn->GetRootComponent());
			Sphere->SetCollisionObjectType(ECC_Pawn);
			Sphere->SetCollisionResponseToAllChannels(ECR_Overlap);
			Sphere->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
			Sphere->SetGenerateOverlapEvents(true);
			Sphere->RegisterComponent();
		}

		~FOverlapFixture()
		{
			Playback.Component->StopDialogue();
			World->SetBegunPlay(false);
			World->DestroyWorld(false);
			GEngine->DestroyWorldContext(World);
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeMoveSpeakerTest, "IronicRPG.Narrative.Movement.RequestLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeMoveSpeakerTest::RunTest(const FString&)
{
	FOverlapFixture F;
	auto* Info = NewObject<UNarrativeMoveSpeakerNodeInfo>();
	Info->Movement.SpeakerGuid = FGuid::NewGuid();
	Info->Movement.PointName = TEXT("Door");
	Info->Movement.Timeout = 0.1f;
	auto* Move = F.Playback.Node(Info, 2);
	Move->OutputPins[0]->PinName = TEXT("Arrived");
	Move->OutputPins[1]->PinName = TEXT("Failed");
	F.Playback.Link(F.Playback.Graph->EntryNode, Move);
	F.Playback.Link(Move, F.Playback.Line(TEXT("Arrived")));
	F.Playback.Link(Move, F.Playback.Line(TEXT("Could not move")), 1);

	auto* Actor = F.World->SpawnActor<ACharacter>(FVector(0, 1000, 88), FRotator::ZeroRotator);
	auto* AI = F.World->SpawnActor<ANarrativeMoveTestController>();
	if (!TestNotNull(TEXT("Speaker pawn"), Actor) || !TestNotNull(TEXT("Speaker AI Controller"), AI)) { return false; }
	AI->Possess(Actor);
	auto* Path = AI->GetPathFollowingComponent();
	auto* Component = F.Playback.Component.Get();
	FDialogueStartContext Context;
	Context.SpeakerActors.Add(Info->Movement.SpeakerGuid, Actor);
	const FVector Destination(400, 1000, 0);
	Context.Points.Add(TEXT("Door"), FTransform(Destination));

	const auto Begin = [&]() { return Component->BeginDialogueWithContext(UNarrativeRuntimeTestDialogue::StaticClass(), Context); };
	const auto Tick = [&]()
	{
		for (int32 Frame = 0; Frame < 2; ++Frame)
		{
			++GFrameCounter;
			F.World->Tick(LEVELTICK_All, 0.15f);
		}
	};
	TestTrue(TEXT("Movement dialogue accepted"), Begin());
	TestEqual(TEXT("Waits for the native request"), Component->GetPlaybackState(), ENarrativePlaybackState::MovingSpeaker);
	if (!TestTrue(TEXT("Real path following has a request"), Path->GetCurrentRequestId().IsValid())) { return false; }
	TestEqual(TEXT("Path uses the named point's world location"), Path->GetPathDestination(), Destination);
	TestFalse(TEXT("Advance cannot bypass movement"), Component->AdvanceDialogue());
	Path->OnPathFinished(EPathFollowingResult::Success, FPathFollowingResultFlags::None);
	TestEqual(TEXT("Navigation callback defers graph execution"), Component->GetPlaybackState(), ENarrativePlaybackState::MovingSpeaker);
	Tick();
	TestEqual(TEXT("Arrival takes output zero"), Component->GetCurrentLine().DialogueText.ToString(), FString(TEXT("Arrived")));
	Component->StopDialogue();

	TestTrue(TEXT("Start another move"), Begin());
	Path->PauseMove(Path->GetCurrentRequestId());
	Tick();
	TestTrue(TEXT("Timeout reports its cause"), Component->LastDiagnostic.Contains(TEXT("timed out")));
	TestEqual(TEXT("Timeout takes failure output"), Component->GetCurrentLine().DialogueText.ToString(), FString(TEXT("Could not move")));
	TestEqual(TEXT("Timeout retires its own path"), Path->GetStatus(), EPathFollowingStatus::Idle);
	Component->StopDialogue();

	TestTrue(TEXT("Start a move before cancellation"), Begin());
	Component->StopDialogue();
	TestEqual(TEXT("Cancellation retires its own path"), Path->GetStatus(), EPathFollowingStatus::Idle);
	TestEqual(TEXT("Cancellation ends dialogue"), F.Playback.Observer->LastReason, ENarrativeEndReason::Cancelled);

	TestTrue(TEXT("Start a move before replacement"), Begin());
	const auto Replacement = AI->MoveTo(FAIMoveRequest(FVector(800, 1000, 0)));
	TestTrue(TEXT("External move replaces dialogue move"), Replacement.MoveId.IsValid());
	Component->StopDialogue();
	TestEqual(TEXT("Cancellation preserves a replacement path"), Path->GetCurrentRequestId().GetID(), Replacement.MoveId.GetID());
	AI->StopMovement();

	Context.Points.Reset();
	TestTrue(TEXT("Missing point can use failure branch"), Begin());
	TestEqual(TEXT("Missing point takes failure output"), Component->GetCurrentLine().DialogueText.ToString(), FString(TEXT("Could not move")));
	Component->StopDialogue();
	Move->OutputPins[1]->Connection = nullptr;
	TestTrue(TEXT("Missing point failure is an accepted request"), Begin());
	TestEqual(TEXT("Missing point without a failure branch fails dialogue"), F.Playback.Observer->LastReason, ENarrativeEndReason::Failed);
	TestTrue(TEXT("Missing point diagnostic names the point"), Component->LastDiagnostic.Contains(TEXT("Door")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeTriggerOverlapTest, "IronicRPG.Narrative.Runtime.TriggerOverlapEntry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeTriggerOverlapTest::RunTest(const FString&)
{
	FOverlapFixture F;
	TestTrue(TEXT("Player fixture is local"), F.Controller->IsLocalController());
	TestTrue(TEXT("Trigger has begun play"), F.Trigger->HasActorBegunPlay());
	TestTrue(TEXT("Pawn has begun play"), F.Pawn->HasActorBegunPlay());
	TestTrue(TEXT("Pawn is possessed"), F.Controller->GetPawn() == F.Pawn && F.Pawn->GetController() == F.Controller);
	TestTrue(TEXT("Trigger volume is registered"), F.Trigger->TriggerVolume->IsRegistered());
	TestEqual(TEXT("Default trigger is disabled"), F.Trigger->TriggerVolume->GetCollisionEnabled(), ECollisionEnabled::NoCollision);
	F.Move(F.Pawn, true);
	TestEqual(TEXT("Disabled overlap cannot start dialogue"), F.Playback.Observer->LineCount, 0);
	F.Move(F.Pawn, false);
	F.Trigger->SetOverlapTriggerEnabled(true);
	APawn* NPC = F.CreatePawn();
	F.Move(NPC, true);
	TestEqual(TEXT("Uncontrolled or AI pawn cannot start player dialogue"), F.Playback.Observer->LineCount, 0);
	F.Move(F.Pawn, true);
	TestEqual(TEXT("Real player capsule overlap starts dialogue"), F.Playback.Observer->LineCount, 1);
	TestTrue(TEXT("Dialogue is active on the player's component"), F.Playback.Component->IsDialogueActive());
	F.Playback.Component->AdvanceDialogue();
	F.AddOverlappingPrimitive();
	TestEqual(TEXT("Another primitive cannot restart a completed dialogue during the same entry"), F.Playback.Observer->LineCount, 1);
	F.Move(F.Pawn, false);
	F.Move(F.Pawn, true);
	TestEqual(TEXT("Full exit and reentry can start again"), F.Playback.Observer->LineCount, 2);
	F.Move(F.Pawn, false);
	TestTrue(TEXT("Leaving the volume does not stop the dialogue"), F.Playback.Component->IsDialogueActive());
	F.Playback.Component->StopDialogue();
	F.Trigger->SetOverlapTriggerEnabled(false);
	F.Move(F.Pawn, true);
	TestEqual(TEXT("Disabling at runtime blocks automatic activation"), F.Playback.Observer->LineCount, 2);
	F.Trigger->SetOverlapTriggerEnabled(true);
	TestEqual(TEXT("Enabling while a player is inside starts once"), F.Playback.Observer->LineCount, 3);
	F.Trigger->SetOverlapTriggerEnabled(true);
	TestEqual(TEXT("Repeated enable is idempotent"), F.Playback.Observer->LineCount, 3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeTriggerBusyTest, "IronicRPG.Narrative.Runtime.TriggerOverlapBusyAndInvalid",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeTriggerBusyTest::RunTest(const FString&)
{
	FOverlapFixture F;
	F.Trigger->SetOverlapTriggerEnabled(true);
	TestTrue(TEXT("An existing dialogue starts"), F.Playback.Begin());
	F.Move(F.Pawn, true);
	TestEqual(TEXT("Busy entry does not replace existing playback"), F.Playback.Observer->LineCount, 1);
	F.Playback.Component->AdvanceDialogue();
	F.AddOverlappingPrimitive();
	TestEqual(TEXT("Busy entry does not queue or retry on another primitive"), F.Playback.Observer->LineCount, 1);
	F.Move(F.Pawn, false);
	F.Move(F.Pawn, true);
	TestEqual(TEXT("Reentry retries after the component is idle"), F.Playback.Observer->LineCount, 2);
	F.Playback.Component->StopDialogue();
	F.Move(F.Pawn, false);
	F.Trigger->DialogueClass = nullptr;
	F.Move(F.Pawn, true);
	TestEqual(TEXT("Missing Dialogue is harmless"), F.Playback.Observer->LineCount, 2);
	TestFalse(TEXT("Missing controller is rejected"), F.Trigger->TryStartDialogue(nullptr));
	F.Trigger->DialogueClass = UNarrativeRuntimeTestDialogue::StaticClass();
	F.Playback.Component->DestroyComponent();
	TestFalse(TEXT("Missing Narrative component is rejected"), F.Trigger->TryStartDialogue(F.Controller));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeTriggerImmediateTest, "IronicRPG.Narrative.Runtime.TriggerOverlapImmediateCompletion",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeTriggerImmediateTest::RunTest(const FString&)
{
	FOverlapFixture F;
	F.Playback.Observer->bAdvanceInCallback = true;
	F.Move(F.Pawn, true);
	F.Trigger->SetOverlapTriggerEnabled(true);
	TestEqual(TEXT("Overlap plus initial scan cannot repeat synchronously completed dialogue"), F.Playback.Observer->LineCount, 1);
	TestEqual(TEXT("Exactly one completion per entry"), F.Playback.Observer->EndCount, 1);
	F.AddOverlappingPrimitive();
	TestEqual(TEXT("Immediate completion does not rearm while inside"), F.Playback.Observer->LineCount, 1);
	F.Move(F.Pawn, false);
	F.Move(F.Pawn, true);
	TestEqual(TEXT("New entry is a new request"), F.Playback.Observer->LineCount, 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeSpeakerContextTest, "IronicRPG.Narrative.Runtime.SpeakerContextLifetime",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeSpeakerContextTest::RunTest(const FString&)
{
	FOverlapFixture F;
	const FGuid Id = FGuid::NewGuid();
	auto* Line = CastChecked<UNarrativeDialogueNodeInfo>(F.Playback.Graph->Nodes.Last()->NodeInfo);
	Line->SpeakerGuid = Id;
	AActor* Speaker = F.World->SpawnActor<AActor>();
	AActor* Replacement = F.World->SpawnActor<AActor>();
	FDialogueSpeakerBinding& Binding = F.Trigger->SpeakerBindings.AddDefaulted_GetRef();
	Binding.SpeakerGuid = Id;
	Binding.Actor = Speaker;
	TestTrue(TEXT("Trigger starts with scene context"), F.Trigger->TryStartDialogue(F.Controller));
	TestEqual(TEXT("First synchronous presentation already sees the speaker"), F.Playback.Observer->ObservedSpeaker.Get(), Speaker);
	TestEqual(TEXT("First presentation already sees the source"), F.Playback.Observer->ObservedSource.Get(), static_cast<AActor*>(F.Trigger));
	TestEqual(TEXT("First presentation exposes identity"), F.Playback.Observer->ObservedSpeakerGuid, Id);
	TStrongObjectPtr<UDialogue> Previous(F.Playback.Component->GetActiveDialogue());
	TestEqual(TEXT("Dialogue instance can resolve the same speaker"), Previous->GetSpeakerActor(Id), Speaker);
	TestEqual(TEXT("Dialogue instance exposes current speaker"), Previous->GetCurrentSpeakerActor(), Speaker);
	TestEqual(TEXT("Dialogue instance exposes its source"), Previous->GetDialogueSource(), static_cast<AActor*>(F.Trigger));
	Binding.Actor = Replacement;
	FDialogueStartContext Rejected;
	Rejected.SourceActor = Replacement;
	Rejected.SpeakerActors.Add(Id, Replacement);
	TestFalse(TEXT("Busy request is rejected"), F.Playback.Component->BeginDialogueWithContext(UNarrativeRuntimeTestDialogue::StaticClass(), Rejected));
	TestEqual(TEXT("Binding edits and rejected requests cannot alter active context"), F.Playback.Component->GetSpeakerActor(Id), Speaker);
	Speaker->Destroy();
	TestNull(TEXT("Destroyed bound actor is unavailable"), F.Playback.Component->GetCurrentSpeakerActor());
	TestTrue(TEXT("Missing actor does not cancel dialogue"), F.Playback.Component->IsDialogueActive());
	F.Playback.Component->StopDialogue();
	TestNull(TEXT("End clears source"), F.Playback.Component->GetDialogueSource());
	TestFalse(TEXT("End clears current speaker identity"), F.Playback.Component->GetCurrentSpeakerGuid().IsValid());
	TestTrue(TEXT("Next request accepts new binding"), F.Trigger->TryStartDialogue(F.Controller));
	TestEqual(TEXT("New session uses replacement"), F.Playback.Component->GetCurrentSpeakerActor(), Replacement);
	TestNull(TEXT("Retained old Dialogue cannot borrow new session context"), Previous->GetSpeakerActor(Id));
	TestNull(TEXT("Retained old Dialogue cannot borrow new source"), Previous->GetDialogueSource());
	F.Playback.Component->StopDialogue();
	TestTrue(TEXT("Legacy class-only entry remains usable"), F.Playback.Begin());
	TestNull(TEXT("Legacy entry cannot inherit prior bindings"), F.Playback.Component->GetCurrentSpeakerActor());
	TestNull(TEXT("Legacy entry cannot inherit prior source"), F.Playback.Component->GetDialogueSource());
	TestEqual(TEXT("Player resolves from owning Controller"), F.Playback.Component->GetActiveDialogue()->GetPlayerActor(), static_cast<AActor*>(F.Pawn));
	APawn* NewPlayer = F.CreatePawn();
	F.Controller->Possess(NewPlayer);
	TestEqual(TEXT("Player query follows the currently possessed Pawn"), F.Playback.Component->GetActiveDialogue()->GetPlayerActor(), static_cast<AActor*>(NewPlayer));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeSpeakerContextValidationTest, "IronicRPG.Narrative.Runtime.SpeakerContextValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeSpeakerContextValidationTest::RunTest(const FString&)
{
	FOverlapFixture F;
	UWorld* OtherWorld = UWorld::CreateWorld(EWorldType::Game, false);
	AActor* ForeignActor = OtherWorld->SpawnActor<AActor>();
	const FGuid Id = FGuid::NewGuid();
	const FGuid UnloadedId = FGuid::NewGuid();
	auto* Line = CastChecked<UNarrativeDialogueNodeInfo>(F.Playback.Graph->Nodes.Last()->NodeInfo);
	Line->SpeakerGuid = Id;
	FDialogueStartContext Context;
	Context.SourceActor = ForeignActor;
	Context.SpeakerActors.Add(Id, ForeignActor);
	Context.SpeakerActors.Add(FGuid(), F.Pawn);
	Context.SpeakerActors.Add(UnloadedId, TSoftObjectPtr<AActor>(FSoftObjectPath(TEXT("/Game/AbsentDialogueMap.AbsentDialogueMap:PersistentLevel.Actor"))));
	TestFalse(TEXT("Invalid class is rejected"), F.Playback.Component->BeginDialogueWithContext(nullptr, Context));
	TestNull(TEXT("Rejected request leaves no context"), F.Playback.Component->GetDialogueSource());
	TestTrue(TEXT("Optional invalid references do not reject playback"), F.Playback.Component->BeginDialogueWithContext(UNarrativeRuntimeTestDialogue::StaticClass(), Context));
	TestNull(TEXT("Other-world speaker is ignored"), F.Playback.Component->GetSpeakerActor(Id));
	TestNull(TEXT("Other-world source is ignored"), F.Playback.Component->GetDialogueSource());
	TestNull(TEXT("Invalid identity is ignored"), F.Playback.Component->GetSpeakerActor(FGuid()));
	TestNull(TEXT("Unloaded actor is not loaded"), F.Playback.Component->GetSpeakerActor(UnloadedId));
	F.Playback.Component->StopDialogue();
	OtherWorld->DestroyWorld(false);
	Context.SourceActor = F.Trigger;
	Context.SpeakerActors.Add(Id, F.Pawn);
	F.Playback.Observer->bAdvanceInCallback = true;
	TestTrue(TEXT("Immediately completed request is accepted"), F.Playback.Component->BeginDialogueWithContext(UNarrativeRuntimeTestDialogue::StaticClass(), Context));
	TestEqual(TEXT("Context exists inside immediate presentation"), F.Playback.Observer->ObservedSpeaker.Get(), static_cast<AActor*>(F.Pawn));
	TestNull(TEXT("Immediate completion clears bindings before Begin returns"), F.Playback.Component->GetSpeakerActor(Id));
	TestNull(TEXT("Immediate completion clears source"), F.Playback.Component->GetDialogueSource());
	return true;
}

namespace NarrativeRuntimeTests
{
	ACameraActor* SetupCamera(FOverlapFixture& F, bool bUseRPGManager = false)
	{
		if (F.Controller->PlayerCameraManager) { F.Controller->PlayerCameraManager->Destroy(); }
		F.Controller->PlayerCameraManager = bUseRPGManager ? F.World->SpawnActor<ARPGPlayerCameraManager>() : F.World->SpawnActor<APlayerCameraManager>();
		F.Controller->PlayerCameraManager->InitializeFor(F.Controller);
		ACameraActor* Original = F.World->SpawnActor<ACameraActor>();
		Original->SetActorLocation(FVector(-500, -500, 300));
		F.Controller->SetViewTarget(Original);
		F.Playback.Component->bEnableDialogueCamera = true;
		F.Playback.Component->DefaultCameraProfile = NewObject<UDialogueCameraProfile>(F.Playback.Component.Get());
		F.Playback.Component->DefaultCameraProfile->BlendInTime = 0.0f;
		F.Playback.Component->DefaultCameraProfile->BlendOutTime = 0.0f;
		return Original;
	}

	UNarrativeDialogueNodeInfo* TriggerLine(FOverlapFixture& F)
	{
		return CastChecked<UNarrativeDialogueNodeInfo>(F.Playback.Graph->EntryNode->OutputPins[0]->Connection->Parent->NodeInfo);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeSetCameraFlowTest, "IronicRPG.Narrative.Camera.SetCameraSceneFlow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeSetCameraFlowTest::RunTest(const FString&)
{
	FOverlapFixture F;
	ACameraActor* Original = SetupCamera(F);
	ACameraActor* SceneA = F.World->SpawnActor<ACameraActor>();
	ACameraActor* SceneB = F.World->SpawnActor<ACameraActor>();
	F.Trigger->CameraBindings.Add(CameraSceneA, SceneA);
	F.Trigger->CameraBindings.Add(CameraSceneB, SceneB);
	UNarrativeRuntimeNode* First = F.Playback.Graph->EntryNode->OutputPins[0]->Connection->Parent;
	TriggerLine(F)->CameraShot.Mode = EDialogueCameraMode::KeepCurrent;
	auto* ShotA = NewObject<UNarrativeSetCameraNodeInfo>();
	ShotA->CameraShot.CameraTag = CameraSceneA;
	auto* CameraA = F.Playback.Node(ShotA);
	auto* ShotB = NewObject<UNarrativeSetCameraNodeInfo>();
	ShotB->CameraShot.CameraTag = CameraSceneB;
	auto* CameraB = F.Playback.Node(ShotB);
	auto* Second = F.Playback.Line(TEXT("second shot"));
	CastChecked<UNarrativeDialogueNodeInfo>(Second->NodeInfo)->CameraShot.Mode = EDialogueCameraMode::KeepCurrent;
	F.Playback.Link(F.Playback.Graph->EntryNode, CameraA);
	F.Playback.Link(CameraA, First);
	F.Playback.Link(First, CameraB);
	F.Playback.Link(CameraB, Second);
	TestTrue(TEXT("Set Camera session starts"), F.Trigger->TryStartDialogue(F.Controller));
	TestEqual(TEXT("Standalone shot applies before the first line"), F.Controller->GetViewTarget(), static_cast<AActor*>(SceneA));
	TestEqual(TEXT("Set Camera immediately yields to dialogue"), F.Playback.Component->GetPlaybackState(), ENarrativePlaybackState::WaitingForAdvance);
	F.Trigger->CameraBindings.Add(CameraSceneB, Original);
	TestTrue(TEXT("Advance through the second camera node"), F.Playback.Component->AdvanceDialogue());
	TestEqual(TEXT("Standalone camera uses the accepted context snapshot"), F.Controller->GetViewTarget(), static_cast<AActor*>(SceneB));
	TestEqual(TEXT("Camera nodes do not emit dialogue lines"), F.Playback.Observer->LineCount, 2);
	TestTrue(TEXT("Complete the dialogue"), F.Playback.Component->AdvanceDialogue());
	TestEqual(TEXT("Completion restores the original view"), F.Controller->GetViewTarget(), static_cast<AActor*>(Original));
	TestFalse(TEXT("Scene cameras remain alive"), SceneA->IsActorBeingDestroyed() || SceneB->IsActorBeingDestroyed());
	ShotA->CameraShot.bUseBlend = true;
	ShotA->CameraShot.bOverrideBlendTime = true;
	ShotA->CameraShot.BlendTime = 1.0f;
	TestTrue(TEXT("Blended standalone shot starts"), F.Trigger->TryStartDialogue(F.Controller));
	TestEqual(TEXT("Blend targets the configured scene camera"), F.Controller->PlayerCameraManager->PendingViewTarget.Target.Get(),
		static_cast<AActor*>(SceneA));
	TestEqual(TEXT("Blending does not block the next line"), F.Playback.Component->GetPlaybackState(), ENarrativePlaybackState::WaitingForAdvance);
	F.Playback.Component->StopDialogue();
	TestEqual(TEXT("Cancellation restores the previous view"), F.Controller->GetViewTarget(), static_cast<AActor*>(Original));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeSetCameraActorTest, "IronicRPG.Narrative.Camera.SetCameraActorAndOwnership",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeSetCameraActorTest::RunTest(const FString&)
{
	FOverlapFixture F;
	ACameraActor* Original = SetupCamera(F, true);
	UNarrativeRuntimeNode* First = F.Playback.Graph->EntryNode->OutputPins[0]->Connection->Parent;
	TriggerLine(F)->CameraShot.Mode = EDialogueCameraMode::KeepCurrent;
	auto* Shot = NewObject<UNarrativeSetCameraNodeInfo>();
	Shot->CameraShot.Mode = EDialogueCameraMode::Actor;
	Shot->CameraShot.FieldOfView = 43.0f;
	auto* CameraNode = F.Playback.Node(Shot);
	F.Playback.Link(F.Playback.Graph->EntryNode, CameraNode);
	F.Playback.Link(CameraNode, First);
	TestTrue(TEXT("Player target works without a current dialogue speaker"), F.Trigger->TryStartDialogue(F.Controller));
	auto* PlayerCamera = Cast<ACameraActor>(F.Controller->GetViewTarget());
	if (!TestNotNull(TEXT("Standalone actor mode creates a camera"), PlayerCamera)) { return false; }
	TestTrue(TEXT("Actor shot uses an owned camera"), PlayerCamera != Original);
	TestEqual(TEXT("Standalone shot preserves framing parameters"), PlayerCamera->GetCameraComponent()->FieldOfView, 43.0f);
	F.Playback.Component->StopDialogue();
	TestTrue(TEXT("Owned camera is cleaned up after cancellation"), PlayerCamera->IsActorBeingDestroyed());
	Shot->CameraShot.Target = EDialogueCameraTarget::Speaker;
	Shot->CameraShot.SpeakerGuid = FGuid::NewGuid();
	APawn* Speaker = F.CreatePawn();
	Speaker->SetActorLocation(FVector(900, 700, 0));
	auto& Binding = F.Trigger->SpeakerBindings.AddDefaulted_GetRef();
	Binding.SpeakerGuid = Shot->CameraShot.SpeakerGuid;
	Binding.Actor = Speaker;
	TestTrue(TEXT("Explicit speaker target starts"), F.Trigger->TryStartDialogue(F.Controller));
	auto* SpeakerCamera = Cast<ACameraActor>(F.Controller->GetViewTarget());
	if (!TestNotNull(TEXT("Speaker framing creates a camera"), SpeakerCamera)) { return false; }
	const FVector Before = SpeakerCamera->GetActorLocation();
	Speaker->AddActorWorldOffset(FVector(70, 30, 0));
	FTSTicker::GetCoreTicker().Tick(0.0f);
	TestTrue(TEXT("Standalone speaker shot tracks the explicit bound actor"),
		SpeakerCamera->GetActorLocation().Equals(Before + FVector(70, 30, 0), 0.1f));
	F.Playback.Component->StopDialogue();
	F.Trigger->SpeakerBindings.Reset();
	TestTrue(TEXT("Missing optional speaker does not cancel dialogue"), F.Trigger->TryStartDialogue(F.Controller));
	TestEqual(TEXT("Missing speaker preserves the current view"), F.Controller->GetViewTarget(), static_cast<AActor*>(Original));
	TestTrue(TEXT("Missing actor has the director diagnostic"), F.Playback.Component->GetCameraDirector()->LastDiagnostic.Contains(TEXT("not bound")));
	F.Playback.Component->StopDialogue();
	Shot->CameraShot.Target = EDialogueCameraTarget::Player;
	auto* AnotherShot = DuplicateObject<UNarrativeSetCameraNodeInfo>(Shot, GetTransientPackage());
	auto* AnotherCamera = F.Playback.Node(AnotherShot);
	auto* Second = F.Playback.Line(TEXT("after external takeover"));
	CastChecked<UNarrativeDialogueNodeInfo>(Second->NodeInfo)->CameraShot.Mode = EDialogueCameraMode::KeepCurrent;
	F.Playback.Link(First, AnotherCamera);
	F.Playback.Link(AnotherCamera, Second);
	TestTrue(TEXT("Ownership test starts"), F.Trigger->TryStartDialogue(F.Controller));
	ACameraActor* External = F.World->SpawnActor<ACameraActor>();
	F.Controller->SetViewTarget(External);
	TestTrue(TEXT("Advance after external camera takeover"), F.Playback.Component->AdvanceDialogue());
	TestEqual(TEXT("Set Camera respects external control"), F.Controller->GetViewTarget(), static_cast<AActor*>(External));
	F.Playback.Component->StopDialogue();
	TestEqual(TEXT("Ending cannot restore over an external owner"), F.Controller->GetViewTarget(), static_cast<AActor*>(External));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeSetCameraPolicyTest, "IronicRPG.Narrative.Camera.SetCameraPolicy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeSetCameraPolicyTest::RunTest(const FString&)
{
	FFixture F;
	auto* Shot = NewObject<UNarrativeSetCameraNodeInfo>();
	auto* Camera = F.Node(Shot);
	auto* Line = F.Line(TEXT("after standalone camera"));
	F.Link(F.Graph->EntryNode, Camera);
	F.Link(Camera, Line);
	TestTrue(TEXT("Opted-out camera does not reject dialogue"), F.Begin());
	TestEqual(TEXT("Camera opt-out still reaches the line"), F.Observer->LineCount, 1);
	F.Component->StopDialogue();
	{
		TGuardValue<EDialogueInteractionMode> Mode(F.Defaults->DefaultInteractionMode, EDialogueInteractionMode::FreeMovement);
		TestTrue(TEXT("FreeMovement request is accepted before node evaluation"), F.Begin());
		TestEqual(TEXT("FreeMovement camera node fails explicitly"), F.Observer->LastReason, ENarrativeEndReason::Failed);
		TestTrue(TEXT("Failure explains the required mode"), F.Component->LastDiagnostic.Contains(TEXT("Focused")));
	}
	Shot->CameraShot.Mode = EDialogueCameraMode::Actor;
	Shot->CameraShot.Target = EDialogueCameraTarget::CurrentSpeaker;
	TestTrue(TEXT("Invalid implicit target request is accepted for evaluation"), F.Begin());
	TestEqual(TEXT("Implicit current speaker is rejected on an independent node"), F.Observer->LastReason, ENarrativeEndReason::Failed);
	Shot->CameraShot.Mode = EDialogueCameraMode::Default;
	TestTrue(TEXT("Unsupported mode request is accepted for evaluation"), F.Begin());
	TestEqual(TEXT("Independent camera requires an explicit shot"), F.Observer->LastReason, ENarrativeEndReason::Failed);
#if WITH_EDITOR
	Shot->bEnabledInEditor = false;
	TGuardValue<EDialogueInteractionMode> Mode(F.Defaults->DefaultInteractionMode, EDialogueInteractionMode::FreeMovement);
	TestTrue(TEXT("Disabled standalone camera bypasses its mode restrictions"), F.Begin());
	TestTrue(TEXT("Disabled camera yields to the line"), F.Component->IsDialogueActive());
#endif
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeSetCameraCancellationTest, "IronicRPG.Narrative.Camera.SetCameraSynchronousCancellation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeSetCameraCancellationTest::RunTest(const FString&)
{
	FOverlapFixture F;
	ACameraActor* Original = SetupCamera(F);
	UNarrativeRuntimeNode* First = F.Playback.Graph->EntryNode->OutputPins[0]->Connection->Parent;
	auto* Shot = NewObject<UNarrativeSetCameraNodeInfo>();
	Shot->CameraShot.Mode = EDialogueCameraMode::Actor;
	auto* Camera = F.Playback.Node(Shot);
	F.Playback.Link(F.Playback.Graph->EntryNode, Camera);
	F.Playback.Link(Camera, First);
	F.Playback.Component->CameraDirectorClass = UNarrativeRuntimeCancellingCameraDirector::StaticClass();
	TestTrue(TEXT("Original camera request remains accepted"), F.Trigger->TryStartDialogue(F.Controller));
	TestFalse(TEXT("Framing callback cancellation ends playback"), F.Playback.Component->IsDialogueActive());
	TestEqual(TEXT("Cancelled camera cannot advance into the next line"), F.Playback.Observer->LineCount, 0);
	TestEqual(TEXT("Cancellation is reported once"), F.Playback.Observer->EndCount, 1);
	TestEqual(TEXT("Cancelled framing keeps the previous view"), F.Controller->GetViewTarget(), static_cast<AActor*>(Original));
	TestNull(TEXT("Cancelled director is released"), F.Playback.Component->GetCameraDirector());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeSceneCameraTest, "IronicRPG.Narrative.Camera.SceneOptionsAndRestore",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeSceneCameraTest::RunTest(const FString&)
{
	FOverlapFixture F;
	ACameraActor* Original = SetupCamera(F);
	ACameraActor* SceneA = F.World->SpawnActor<ACameraActor>();
	ACameraActor* SceneB = F.World->SpawnActor<ACameraActor>();
	F.Trigger->CameraBindings.Add(CameraSceneA, SceneA);
	F.Trigger->CameraBindings.Add(CameraSceneB, SceneB);
	F.Playback.Component->DefaultCameraProfile->DefaultShot.Mode = EDialogueCameraMode::SceneCamera;
	F.Playback.Component->DefaultCameraProfile->DefaultShot.CameraTag = CameraSceneA;
	F.Playback.Component->DefaultCameraProfile->BlendInTime = 1.0f;
	F.Playback.Component->DefaultCameraProfile->BlendOutTime = 1.0f;
	UNarrativeRuntimeNode* First = F.Playback.Graph->EntryNode->OutputPins[0]->Connection->Parent;
	auto* OptionsInfo = NewObject<UNarrativePlayerOptionsNodeInfo>();
	OptionsInfo->Options.AddDefaulted();
	UNarrativeRuntimeNode* Options = F.Playback.Node(OptionsInfo);
	UNarrativeRuntimeNode* Second = F.Playback.Line(TEXT("second camera"));
	auto* SecondInfo = CastChecked<UNarrativeDialogueNodeInfo>(Second->NodeInfo);
	SecondInfo->CameraShot.Mode = EDialogueCameraMode::SceneCamera;
	SecondInfo->CameraShot.CameraTag = CameraSceneB;
	F.Playback.Link(First, Options);
	F.Playback.Link(Options, Second);
	F.Playback.Component->bEnableDialogueCamera = false;
	TestTrue(TEXT("Camera disabled still accepts dialogue"), F.Trigger->TryStartDialogue(F.Controller));
	TestEqual(TEXT("Disabled camera preserves view"), F.Controller->GetViewTarget(), static_cast<AActor*>(Original));
	F.Playback.Component->StopDialogue();
	F.Playback.Component->bEnableDialogueCamera = true;
	TestTrue(TEXT("Trigger camera context accepted"), F.Trigger->TryStartDialogue(F.Controller));
	TestEqual(TEXT("Default profile resolves scene binding"), F.Controller->GetViewTarget(), static_cast<AActor*>(SceneA));
	TestNull(TEXT("Default Use Blend off cuts immediately despite profile duration"), F.Controller->PlayerCameraManager->PendingViewTarget.Target.Get());
	F.Trigger->CameraBindings.Add(CameraSceneB, Original);
	F.Playback.Component->AdvanceDialogue();
	TestEqual(TEXT("Options preserve previous camera"), F.Controller->GetViewTarget(), static_cast<AActor*>(SceneA));
	TestTrue(TEXT("Choose option"), F.Playback.Component->SelectOption(F.Playback.Component->GetCurrentOptions()[0].OptionGuid));
	TestEqual(TEXT("Node override uses snapshotted scene binding"), F.Controller->GetViewTarget(), static_cast<AActor*>(SceneB));
	F.Playback.Component->AdvanceDialogue();
	TestEqual(TEXT("Normal completion restores original view"), F.Controller->GetViewTarget(), static_cast<AActor*>(Original));
	TestNull(TEXT("Use Blend off also cuts directly on restoration"), F.Controller->PlayerCameraManager->PendingViewTarget.Target.Get());
	TestNull(TEXT("Director released after completion"), F.Playback.Component->GetCameraDirector());
	F.Trigger->CameraBindings.Reset();
	F.Playback.Observer->bAdvanceInCallback = true;
	TestTrue(TEXT("Missing camera does not reject playback"), F.Trigger->TryStartDialogue(F.Controller));
	TestEqual(TEXT("Missing binding preserves view"), F.Controller->GetViewTarget(), static_cast<AActor*>(Original));
	F.Playback.Component->StopDialogue();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeActorCameraTest, "IronicRPG.Narrative.Camera.ActorFramingTrackingAndCleanup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeActorCameraTest::RunTest(const FString&)
{
	FOverlapFixture F;
	ACameraActor* Original = SetupCamera(F);
	auto* Info = TriggerLine(F);
	Info->SpeakerGuid = FGuid::NewGuid();
	Info->CameraShot.Mode = EDialogueCameraMode::Actor;
	Info->CameraShot.FieldOfView = 42.0f;
	Info->CameraShot.LookAtSocket = TEXT("MissingSocketUsesBounds");
	APawn* Target = F.CreatePawn();
	FDialogueSpeakerBinding& Binding = F.Trigger->SpeakerBindings.AddDefaulted_GetRef();
	Binding.SpeakerGuid = Info->SpeakerGuid;
	Binding.Actor = Target;
	TestTrue(TEXT("Actor shot accepted"), F.Trigger->TryStartDialogue(F.Controller));
	auto* Camera = Cast<ACameraActor>(F.Controller->GetViewTarget());
	if (!TestNotNull(TEXT("Runtime camera generated without placed shot camera"), Camera)) { return false; }
	TestTrue(TEXT("Generated camera differs from gameplay view"), Camera != Original);
	TestEqual(TEXT("Shot field of view applied"), Camera->GetCameraComponent()->FieldOfView, 42.0f);
	const FVector Initial = Camera->GetActorLocation();
	Target->AddActorWorldOffset(FVector(40, 20, 0));
	FTSTicker::GetCoreTicker().Tick(0.0f);
	TestTrue(TEXT("Camera follows actor translation"), Camera->GetActorLocation().Equals(Initial + FVector(40, 20, 0), 0.1f));
	const FVector LastPose = Camera->GetActorLocation();
	Target->Destroy();
	FTSTicker::GetCoreTicker().Tick(0.0f);
	TestTrue(TEXT("Unavailable actor freezes last pose"), Camera->GetActorLocation().Equals(LastPose));
	TestTrue(TEXT("Dialogue continues after missing target"), F.Playback.Component->IsDialogueActive());
	F.Playback.Component->StopDialogue();
	TestEqual(TEXT("Cancellation restores original view"), F.Controller->GetViewTarget(), static_cast<AActor*>(Original));
	TestTrue(TEXT("Zero-blend runtime camera cleaned up"), Camera->IsActorBeingDestroyed());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeCameraOwnershipTest, "IronicRPG.Narrative.Camera.ExternalTakeoverAndCharacterTransition",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeCameraOwnershipTest::RunTest(const FString&)
{
	FOverlapFixture F;
	SetupCamera(F, true);
	ACameraActor* Scene = F.World->SpawnActor<ACameraActor>();
	ACameraActor* External = F.World->SpawnActor<ACameraActor>();
	F.Trigger->CameraBindings.Add(CameraSceneA, Scene);
	auto* Info = TriggerLine(F);
	Info->CameraShot.Mode = EDialogueCameraMode::SceneCamera;
	Info->CameraShot.CameraTag = CameraSceneA;
	TestTrue(TEXT("Scripted view starts"), F.Trigger->TryStartDialogue(F.Controller));
	TStrongObjectPtr<UNarrativeCameraDirector> OldDirector(F.Playback.Component->GetCameraDirector());
	F.Controller->SetViewTarget(External);
	OldDirector->ApplyShot(Info->CameraShot);
	TestEqual(TEXT("Subsequent nodes cannot reclaim external takeover"), F.Controller->GetViewTarget(), static_cast<AActor*>(External));
	F.Playback.Component->StopDialogue();
	TestEqual(TEXT("Old ending cannot restore over external view"), F.Controller->GetViewTarget(), static_cast<AActor*>(External));
	TestTrue(TEXT("New dialogue has its own camera request"), F.Trigger->TryStartDialogue(F.Controller));
	OldDirector->End();
	TestEqual(TEXT("Old director cannot end new view"), F.Controller->GetViewTarget(), static_cast<AActor*>(Scene));
	auto* Manager = CastChecked<ARPGPlayerCameraManager>(F.Controller->PlayerCameraManager);
	APawn* NewPawn = F.CreatePawn();
	int32 Completions = 0;
	Manager->ActorCameraViewTransition(NewPawn, 0.25f, nullptr, [&](FVector, FRotator)
	{
		++Completions;
		F.Controller->Possess(NewPawn);
		F.Controller->SetViewTarget(NewPawn);
	}, false);
	F.Playback.Component->StopDialogue();
	F.Controller->PlayerCameraManager->UpdateCamera(0.5f);
	TestEqual(TEXT("Camera arbitration preserves character handoff callback"), Completions, 1);
	TestEqual(TEXT("New pawn view remains authoritative"), F.Controller->GetViewTarget(), static_cast<AActor*>(NewPawn));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeCameraBlendTest, "IronicRPG.Narrative.Camera.ActorBlendOutAndImmediateCompletion",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeCameraBlendTest::RunTest(const FString&)
{
	FOverlapFixture F;
	ACameraActor* Original = SetupCamera(F, true);
	F.Playback.Component->DefaultCameraProfile->BlendOutTime = 0.2f;
	auto* Info = TriggerLine(F);
	Info->CameraShot.Mode = EDialogueCameraMode::Actor;
	Info->CameraShot.Target = EDialogueCameraTarget::Player;
	Info->CameraShot.bUseBlend = true;
	TestTrue(TEXT("Player framing needs no speaker or placed camera binding"), F.Trigger->TryStartDialogue(F.Controller));
	ACameraActor* FirstCamera = Cast<ACameraActor>(F.Controller->GetViewTarget());
	if (!TestNotNull(TEXT("Generated player camera"), FirstCamera)) { return false; }
	auto* Director = F.Playback.Component->GetCameraDirector();
	FDialogueCameraShot Next = Info->CameraShot;
	Next.CameraOffset = FVector(250, -50, 10);
	Next.bOverrideBlendTime = true;
	Next.BlendTime = 0.2f;
	Director->ApplyShot(Next);
	ACameraActor* SecondCamera = Cast<ACameraActor>(F.Controller->GetViewTarget());
	TestTrue(TEXT("Different actor framing has distinct incoming camera for blending"), SecondCamera && SecondCamera != FirstCamera);
	TestFalse(TEXT("Outgoing camera lives through shot blend"), FirstCamera->IsActorBeingDestroyed());
	F.Controller->PlayerCameraManager->UpdateCamera(0.25f);
	F.Playback.Component->StopDialogue();
	TestEqual(TEXT("Blend-out targets original view"), F.Controller->GetViewTarget(), static_cast<AActor*>(Original));
	if (SecondCamera) { TestFalse(TEXT("Owned camera remains during blend-out"), SecondCamera->IsActorBeingDestroyed()); }
	F.Controller->PlayerCameraManager->UpdateCamera(0.3f);
	{
		TGuardValue<uint64> FrameGuard(GFrameCounter, GFrameCounter + 1);
		F.World->GetTimerManager().Tick(0.001f);
		++GFrameCounter;
		F.World->GetTimerManager().Tick(0.4f);
	}
	TestTrue(TEXT("Retired outgoing camera is destroyed"), FirstCamera->IsActorBeingDestroyed());
	if (SecondCamera) { TestTrue(TEXT("Retired final camera is destroyed"), SecondCamera->IsActorBeingDestroyed()); }
	F.Playback.Observer->bAdvanceInCallback = true;
	Info->CameraShot.bUseBlend = false;
	TestTrue(TEXT("Immediate completion still accepts request"), F.Trigger->TryStartDialogue(F.Controller));
	TestNull(TEXT("Immediate completion leaves no director"), F.Playback.Component->GetCameraDirector());
	TestEqual(TEXT("Immediate completion restores view before returning"), F.Controller->GetViewTarget(), static_cast<AActor*>(Original));
	TestNull(TEXT("Disabled blend cannot leave a restore transition pending"), F.Controller->PlayerCameraManager->PendingViewTarget.Target.Get());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeCameraCutsceneTest, "IronicRPG.Narrative.Camera.CutsceneYieldAndResume",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeCameraCutsceneTest::RunTest(const FString&)
{
	FOverlapFixture F;
	TStrongObjectPtr<UGameInstance> GameInstance(NewObject<UGameInstance>(GEngine));
	F.World->SetGameInstance(GameInstance.Get());
	F.LocalPlayer->PlayerController = F.Controller;
	ACameraActor* Original = SetupCamera(F, true);
	ACameraActor* Scene = F.World->SpawnActor<ACameraActor>();
	ACameraActor* Cinematic = F.World->SpawnActor<ACameraActor>();
	F.Trigger->CameraBindings.Add(CameraSceneA, Scene);
	TriggerLine(F)->CameraShot.Mode = EDialogueCameraMode::SceneCamera;
	TriggerLine(F)->CameraShot.CameraTag = CameraSceneA;
	UNarrativeRuntimeNode* First = F.Playback.Graph->EntryNode->OutputPins[0]->Connection->Parent;
	auto* CutInfo = NewObject<UNarrativeCutsceneNodeInfo>();
	CutInfo->Cutscene = NewObject<ULevelSequence>(CutInfo);
	CutInfo->Cutscene->Initialize();
	UMovieScene* Movie = CutInfo->Cutscene->GetMovieScene();
	Movie->SetTickResolutionDirectly(FFrameRate(24, 1));
	Movie->SetPlaybackRange(0, 24);
	const FGuid Binding = Movie->AddPossessable(TEXT("CinematicCamera"), ACameraActor::StaticClass());
	CutInfo->Cutscene->BindPossessableObject(Binding, *Cinematic, F.World);
	auto* Track = CastChecked<UMovieSceneCameraCutTrack>(Movie->AddCameraCutTrack(UMovieSceneCameraCutTrack::StaticClass()));
	auto* Section = CastChecked<UMovieSceneCameraCutSection>(Track->CreateNewSection());
	Section->SetRange(TRange<FFrameNumber>(0, 24));
	Section->SetCameraBindingID(UE::MovieScene::FRelativeObjectBindingID(Binding));
	Section->SetCompletionMode(EMovieSceneCompletionMode::RestoreState);
	Track->AddSection(*Section);
	UNarrativeRuntimeNode* Cut = F.Playback.Node(CutInfo);
	UNarrativeRuntimeNode* After = F.Playback.Line(TEXT("after camera cut"));
	CastChecked<UNarrativeDialogueNodeInfo>(After->NodeInfo)->CameraShot.Mode = EDialogueCameraMode::KeepCurrent;
	F.Playback.Link(First, Cut);
	F.Playback.Link(Cut, After);
	TestTrue(TEXT("Start scene camera"), F.Trigger->TryStartDialogue(F.Controller));
	F.Playback.Component->AdvanceDialogue();
	ULevelSequencePlayer* Player = nullptr;
	for (TActorIterator<ALevelSequenceActor> It(F.World); It; ++It)
	{
		if (IsValid(*It) && !It->IsActorBeingDestroyed()) { Player = It->GetSequencePlayer(); break; }
	}
	if (!TestNotNull(TEXT("Real sequence player"), Player)) { return false; }
	Player->Update(0.1f);
	TestEqual(TEXT("Sequencer camera cuts own view while playing"), F.Controller->GetViewTarget(), static_cast<AActor*>(Cinematic));
	FTSTicker::GetCoreTicker().Tick(0.0f);
	TestEqual(TEXT("Director cannot fight Sequencer"), F.Controller->GetViewTarget(), static_cast<AActor*>(Cinematic));
	for (int32 Index = 0; Index < 20 && F.Playback.Component->GetPlaybackState() == ENarrativePlaybackState::PlayingCutscene; ++Index) { Player->Update(0.1f); }
	TestEqual(TEXT("Natural cutscene completion restores dialogue camera"), F.Controller->GetViewTarget(), static_cast<AActor*>(Scene));
	TestEqual(TEXT("Playback continues after sequence"), F.Playback.Component->GetCurrentLine().DialogueText.ToString(), FString(TEXT("after camera cut")));
	F.Playback.Component->StopDialogue();
	TestEqual(TEXT("Dialogue restores original gameplay camera"), F.Controller->GetViewTarget(), static_cast<AActor*>(Original));
	return true;
}

namespace NarrativeRuntimeTests
{
	struct FReplayFixture
	{
		FOverlapFixture F;
		USaveSystemSettings* Settings = GetMutableDefault<USaveSystemSettings>();
		FString PreviousPrefix = Settings->SaveSlotPrefix;
		FString TestPrefix = FString(TEXT("NarrativeReplayAutomation_")) + FGuid::NewGuid().ToString() + TEXT(".");
		TStrongObjectPtr<UGameInstance> GameInstance{ NewObject<UGameInstance>(GEngine) };
		UDialogueSubsystem* Progress = nullptr;

		FReplayFixture()
		{
			// Isolate metadata created by subsystem initialization from the user's real save slots.
			Settings->SaveSlotPrefix = TestPrefix;
			GameInstance->InitializeStandalone(FName(*FGuid::NewGuid().ToString()));
			Progress = GameInstance->GetSubsystem<UDialogueSubsystem>();
			check(Progress);
			F.World->SetGameInstance(GameInstance.Get());
			F.Trigger->DialogueClass = UNarrativeRuntimeOnceDialogue::StaticClass();
		}

		~FReplayFixture()
		{
			F.Playback.Observer->OnEnded = nullptr;
			F.Playback.Component->StopDialogue();
			F.World->SetGameInstance(nullptr);
			UWorld* InstanceWorld = GameInstance->GetWorld();
			GameInstance->Shutdown();
			InstanceWorld->DestroyWorld(false);
			GEngine->DestroyWorldContext(InstanceWorld);
			UGameplayStatics::DeleteGameInSlot(TestPrefix + Settings->MetaDataSaveSlotName, 0);
			Settings->SaveSlotPrefix = PreviousPrefix;
		}

		FGuid Id() const { return GetDefault<UNarrativeRuntimeOnceDialogue>()->DialogueId; }
	};
}

#if WITH_EDITOR
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDialoguePartySpeakerTest, "IronicRPG.Narrative.Trigger.PartySpeakerPreparation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDialoguePartySpeakerTest::RunTest(const FString&)
{
	using namespace NarrativeRuntimeTests;
	auto Fixture = MakeShared<FReplayFixture>();
	UWorld* World = Fixture->GameInstance->GetWorld();
	auto* Characters = Fixture->GameInstance->GetSubsystem<UCharacterSubsystem>();
	if (!TestNotNull(TEXT("Character subsystem"), Characters)) { return false; }
	auto LoadCharacter = [this](const TCHAR* Path)
	{
		auto* Asset = LoadObject<UCharacterAsset>(nullptr, Path);
		return TestNotNull(TEXT("Character asset"), Asset) ? Asset->GetId() : FRPGId();
	};
	const FRPGId PlayerId = LoadCharacter(TEXT("/Game/DataAssets/Character/DA_Atom.DA_Atom"));
	const FRPGId FirstId = LoadCharacter(TEXT("/Game/DataAssets/Character/DA_Galaxy.DA_Galaxy"));
	const FRPGId SecondId = LoadCharacter(TEXT("/Game/DataAssets/Character/DA_Optics.DA_Optics"));
	if (!PlayerId.IsValid() || !FirstId.IsValid() || !SecondId.IsValid()) { return false; }
	World->InitializeActorsForPlay(FURL());
	FindFProperty<FClassProperty>(UCharacterSubsystem::StaticClass(), TEXT("PlayableCharacterClass"))
		->SetObjectPropertyValue_InContainer(Characters, ABaseCharacter::StaticClass());
	FCharacterSaveModule PartySave;
	for (const FRPGId& Id : { PlayerId, FirstId, SecondId }) { PartySave.Roster.FindOrAdd(Id).bUnlocked = true; }
	Characters->LoadDataFrom(FInstancedStruct::Make(PartySave));
	const auto Setup = Characters->SpawnNewPartyMembersCoreAsync({ PlayerId }, FVector::ZeroVector, FRotator::ZeroRotator,
		ESpawnPartyMode::KeepControlSameCharacter);
	const double Deadline = FPlatformTime::Seconds() + 12.0;
	auto Step = [this, Fixture, World, Characters, FirstId, SecondId, Setup, Deadline, Phase = 0,
		Player = static_cast<APlayerController*>(nullptr), Component = static_cast<UNarrativeSystemComponent*>(nullptr),
		Trigger = static_cast<ADialogueTrigger*>(nullptr), Pawn = static_cast<ABaseCharacter*>(nullptr),
		OriginalPosition = FVector::ZeroVector, Replaced = MakeShared<TOptional<bool>>(), Expired = MakeShared<TOptional<bool>>()]() mutable
	{
		if (FPlatformTime::Seconds() > Deadline)
		{
			AddError(FString::Printf(TEXT("Party speaker fixture timed out in phase %d."), Phase));
			return true;
		}
		World->Tick(LEVELTICK_All, 0.016f);
		if (Phase == 0)
		{
			if (!Setup.IsDone()) { return false; }
			if (!TestTrue(TEXT("Player party initialized"), Setup.WasSuccessful() && Setup.GetResult().IsSuccess())) { return true; }
			Pawn = Characters->GetPlayerCharacter();
			if (!TestNotNull(TEXT("Player pawn"), Pawn)) { return true; }
			Player = World->SpawnActor<APlayerController>();
			Player->Player = NewObject<ULocalPlayer>(GEngine);
			Player->Possess(Pawn);
			Component = NewObject<UNarrativeSystemComponent>(Player);
			Player->AddInstanceComponent(Component);
			Component->RegisterComponent();
			Trigger = World->SpawnActor<ADialogueTrigger>();
			Trigger->DialogueClass = UNarrativeRuntimeReplayableDialogue::StaticClass();
			auto& Binding = Trigger->SpeakerBindings.AddDefaulted_GetRef();
			Binding.SpeakerGuid = FGuid::NewGuid();
			Binding.Source = EDialogueSpeakerBindingSource::PartyMember;
			Binding.PartyCharacterId = FirstId;
			Binding.IfMissing = EDialogueMissingPartyMember::AddToParty;
			OriginalPosition = Pawn->GetActorLocation();
			TestNull(TEXT("An absent party member cannot resolve before preparation"), Trigger->GetBoundSpeakerActor(Binding.SpeakerGuid));
			Trigger->RequestStartDialogue(Player);
			Phase = 1;
			return false;
		}

		auto& Binding = Trigger->SpeakerBindings[0];
		if (Phase == 1)
		{
			if (!Component->IsDialogueActive()) { return false; }
			ABaseCharacter* First = Characters->GetPartyMemberInstanceById(FirstId);
			TestNotNull(TEXT("Added party actor initialized"), First);
			TestEqual(TEXT("Trigger resolves the party instance"), Trigger->GetBoundSpeakerActor(Binding.SpeakerGuid), static_cast<AActor*>(First));
			TestEqual(TEXT("Playback binds to the prepared actor"),
				Component->GetActiveDialogue()->GetSpeakerActor(Binding.SpeakerGuid), static_cast<AActor*>(First));
			Component->StopDialogue();

			Binding.PartyCharacterId = SecondId;
			Binding.IfMissing = EDialogueMissingPartyMember::ReplacePartySlot;
			Binding.PartySlot = 1;
			auto Blocked = MakeShared<TOptional<bool>>();
			Trigger->PrepareDialogueParty(Player, [Blocked](bool bReady) { Blocked->Emplace(bReady); });
			TestTrue(TEXT("Cannot replace the controlled slot"), Blocked->IsSet() && !Blocked->GetValue());
			TestTrue(TEXT("Rejected replacement retains original member"), Characters->IsPartyMember(FirstId));
			Binding.PartySlot = 2;
			Trigger->PrepareDialogueParty(Player, [Replaced](bool bReady) { Replaced->Emplace(bReady); });
			Phase = 2;
			return false;
		}

		if (Phase == 2)
		{
			if (!Replaced->IsSet()) { return false; }
			TestTrue(TEXT("Missing speaker replaces slot two"), Replaced->GetValue());
			TestFalse(TEXT("Old member was removed"), Characters->IsPartyMember(FirstId));
			TestEqual(TEXT("Replacement occupies the requested slot"), Characters->GetPartyIndexById(SecondId), 1);
			TestTrue(TEXT("Controlled pawn and position are preserved"),
				Player->GetPawn() == Pawn && Pawn->GetActorLocation().Equals(OriginalPosition));

			Binding.PartyCharacterId = FirstId;
			Trigger->PrepareDialogueParty(Player, [Expired](bool bReady) { Expired->Emplace(bReady); },
				[Checks = 0]() mutable { return ++Checks < 3; });
			Phase = 3;
			return false;
		}

		if (!Expired->IsSet()) { return false; }
		TestFalse(TEXT("A request that expires during preparation cannot commit"), Expired->GetValue());
		TestTrue(TEXT("Expired request retains the previous roster"), Characters->IsPartyMember(SecondId) && !Characters->IsPartyMember(FirstId));
		TestTrue(TEXT("Uncommitted candidate was removed"), Characters->FindCharactersById(FirstId).IsEmpty());

		FFixture SequenceDialogue;
		TStrongObjectPtr<ULevelSequence> Sequence(NewObject<ULevelSequence>());
		Sequence->Initialize();
		Sequence->GetMovieScene()->SetPlaybackRange(0, 24000);
		const FName Slot(TEXT("Companion"));
		const FGuid SpeakerGuid = FGuid::NewGuid();
		auto* Preview = World->SpawnActor<AActor>();
		const FGuid ObjectBinding = NarrativeSequenceTestBindings::AddReplaceable(*Sequence, *Preview, Slot);
		if (!TestTrue(TEXT("Party Sequence has a Replaceable binding"), ObjectBinding.IsValid())) { return true; }
		auto* Info = NewObject<UNarrativeCutsceneNodeInfo>();
		Info->Cutscene = Sequence.Get();
		Info->SpeakerAssignments.Add(Slot, SpeakerGuid);
		auto* Intro = SequenceDialogue.Line(TEXT("Before the party Sequence"));
		SequenceDialogue.Link(SequenceDialogue.Graph->EntryNode, Intro);
		SequenceDialogue.Link(Intro, SequenceDialogue.Node(Info));
		auto* Member = Characters->GetPartyMemberInstanceById(SecondId);
		Binding.SpeakerGuid = SpeakerGuid;
		Binding.PartyCharacterId = SecondId;
		const auto Context = Trigger->BuildStartContext(Player, { Pawn, Member });
		if (!TestTrue(TEXT("Party Sequence Dialogue starts with the Trigger context"),
			Component->BeginDialogueWithContext(UNarrativeRuntimeTestDialogue::StaticClass(), Context))) { return true; }
		auto& Speaker = Component->GetActiveDialogue()->Speakers.AddDefaulted_GetRef();
		Speaker.SpeakerGuid = SpeakerGuid;
		Speaker.SpeakerSource = ESpeakerSource::CharacterId;
		Speaker.SpeakerId = SecondId;
		Component->AdvanceDialogue();
		auto* SequencePlayer = Component->GetActiveSequencePlayer();
		if (TestNotNull(TEXT("Trigger's party member binding is ready before playback"), SequencePlayer))
		{
			const auto Actors = SequencePlayer->GetBoundObjects(UE::MovieScene::FFixedObjectBindingID(ObjectBinding, MovieSceneSequenceID::Root));
			TestTrue(TEXT("Replaceable selects the exact registered member"), Member && Actors == TArray<UObject*>{ Member });
			TestEqual(TEXT("Dialogue and Sequencer agree on the party member"), Component->GetSpeakerActor(SpeakerGuid), static_cast<AActor*>(Member));
		}
		Component->StopDialogue();
		TestTrue(TEXT("Sequence does not alter the party roster"), Characters->IsPartyMember(SecondId) && !Characters->IsPartyMember(FirstId));
		const FRPGId LeavingId = Pawn->GetId();
		TestTrue(TEXT("The controlled character can become required"), Characters->SetPartyMemberRequired(LeavingId, true));
		const auto BlockedLeave = Characters->BeginCharacterTemporaryLeaveAsync(LeavingId);
		TestTrue(TEXT("Required characters need an explicit release before leaving"), BlockedLeave.IsDone() && !BlockedLeave.GetResult().IsSuccess());
		const auto Leave = Characters->BeginCharacterTemporaryLeaveAsync(LeavingId, true);
		if (!TestTrue(TEXT("The controlled character can take leave"), Leave.IsDone() && Leave.GetResult().IsSuccess())) { return true; }
		TestTrue(TEXT("Leave hands control to the remaining party member"), Player->GetPawn() == Member && Characters->GetPlayerCharacter() == Member);
		TestTrue(TEXT("Leave releases the requirement and keeps unlock"), !Characters->IsPartyMemberRequired(LeavingId) &&
			!Characters->IsPartyMember(LeavingId) && Characters->GetCharacterRosterState(LeavingId).bUnlocked &&
			Characters->GetCharacterRosterState(LeavingId).bTemporarilyAway);
		return true;
	};
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(MoveTemp(Step)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeConditionalStartRuntimeTest, "IronicRPG.Narrative.ConditionalStarts.SelectionAndReplay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeConditionalStartRuntimeTest::RunTest(const FString&)
{
	FReplayFixture R;
	auto& F = R.F.Playback;
	const auto MakeStart = [&](FName Name, int32 Priority, bool bAuto, bool bInvert)
	{
		auto* Info = NewObject<UNarrativeConditionalStartInfo>();
		Info->StartId = FGuid::NewGuid();
		Info->StartName = Name;
		Info->Priority = Priority;
		Info->bIncludeInAuto = bAuto;
		FWorldConditionRPGPredicate Predicate;
		Predicate.Condition = NewObject<UNarrativeRuntimeTrueCondition>(Info);
		Info->EnterConditions.Conditions.AddCondition(
			FWorldConditionEditable(0, EWorldConditionOperator::Copy, bInvert, FConstStructView::Make(Predicate)));
		auto* Start = F.Node(Info);
		Start->InputPin = nullptr;
		F.Graph->ConditionalStarts.Add(Start);
		F.Link(Start, F.Line(*Name.ToString()));
		return Info;
	};
	auto* Low = MakeStart(TEXT("Low"), 10, true, false);
	auto* High = MakeStart(TEXT("High"), 20, true, false);
	const auto* Closed = MakeStart(TEXT("Closed"), 30, true, true);
	FDialogueStartSelection Selection;
	const auto Try = [&]() { return R.F.Trigger->TryStartDialogueWithSelection(R.F.Controller, Selection); };

	TestTrue(TEXT("Auto finds a matching start"), Try());
	TestEqual(TEXT("Priority beats insertion order and false conditions"), F.Component->GetCurrentLine().DialogueText.ToString(), FString(TEXT("High")));
	F.Component->AdvanceDialogue();
	TestEqual(TEXT("Only chosen start counted"), R.Progress->GetStartCompletionCount(R.Id(), High->StartId), int64(1));
	TestEqual(TEXT("Default remains unplayed"), R.Progress->GetDialogueCompletionCount(R.Id()), int64(0));

	Selection.Mode = EDialogueStartMode::Specific;
	Selection.StartId = Closed->StartId;
	TestFalse(TEXT("Specific start respects its condition"), Try());
	TestTrue(TEXT("Specific condition failure has a reason"), F.Component->LastDiagnostic.Contains(TEXT("not met")));
	Selection.StartId = High->StartId;
	TestFalse(TEXT("Specific start respects replay"), Try());
	Selection.StartId.Invalidate();
	TestFalse(TEXT("Missing specific start fails"), Try());

	Selection.Mode = EDialogueStartMode::Auto;
	TestTrue(TEXT("Auto skips completed high priority start"), Try());
	TestEqual(TEXT("Lower priority plays next"), F.Component->GetCurrentLine().DialogueText.ToString(), FString(TEXT("Low")));
	F.Component->AdvanceDialogue();

	High->Priority = Low->Priority;
	TestFalse(TEXT("Conflicting auto priorities are rejected at runtime"), Try());
	TestTrue(TEXT("Conflict diagnostic"), F.Component->LastDiagnostic.Contains(TEXT("duplicate Auto Start priority")));
	High->bIncludeInAuto = false;
	TestTrue(TEXT("Manual-only start is excluded from Auto conflict checks"), Try());
	TestEqual(TEXT("Auto falls back to Default Start"), F.Component->GetCurrentLine().DialogueText.ToString(), FString(TEXT("Entered trigger")));
	F.Component->StopDialogue();

	Selection.Mode = EDialogueStartMode::Default;
	TestTrue(TEXT("Default Start may be requested directly"), Try());
	F.Component->AdvanceDialogue();
	TestEqual(TEXT("Default count is separate"), R.Progress->GetDialogueCompletionCount(R.Id()), int64(1));
	TestEqual(TEXT("Low start count is separate"), R.Progress->GetStartCompletionCount(R.Id(), Low->StartId), int64(1));
	return true;
}
#endif

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeRetiredPointSaveTest, "IronicRPG.Narrative.Replay.RetiredPointSaveCompatibility",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeRetiredPointSaveTest::RunTest(const FString&)
{
	FReplayFixture R;
	const FGuid RetiredPointId = FGuid::NewGuid();
	FDialogueProgressSaveData OldData;
	OldData.PlaybackPointCounts.FindOrAdd(R.Id()).Counts.Add(RetiredPointId, 3);
	FInstancedStruct Module;
	Module.InitializeAs<FDialogueProgressSaveData>(OldData);
	R.Progress->LoadDataFrom(Module);

	TestFalse(TEXT("Retired point completion does not block the default Start"), R.Progress->HasCompletedDialogue(R.Id()));
	TestTrue(TEXT("Trigger plays from Start"), R.F.Trigger->TryStartDialogue(R.F.Controller));
	R.F.Playback.Component->AdvanceDialogue();

	R.Progress->SaveDataTo(Module);
	TStrongObjectPtr<URPGSaveGame> Save(NewObject<URPGSaveGame>());
	Save->SaveModules.Add(R.Progress->GetSaveModuleType(), Module);
	TArray<uint8> Bytes;
	if (!TestTrue(TEXT("Compatibility data serializes"), UGameplayStatics::SaveGameToMemory(Save.Get(), Bytes))) { return false; }
	TStrongObjectPtr<URPGSaveGame> Loaded(Cast<URPGSaveGame>(UGameplayStatics::LoadGameFromMemory(Bytes)));
	if (!TestNotNull(TEXT("Compatibility data deserializes"), Loaded.Get())) { return false; }
	const auto& RewrittenModule = Loaded->SaveModules.FindChecked(R.Progress->GetSaveModuleType());
	const auto& Data = RewrittenModule.Get<FDialogueProgressSaveData>();
	const auto* Retired = Data.PlaybackPointCounts.Find(R.Id());
	if (!TestNotNull(TEXT("Retired counts survive a save rewrite"), Retired)) { return false; }
	TestEqual(TEXT("Default playback leaves the retired count untouched"), Retired->Counts.FindRef(RetiredPointId), int64(3));
	TestEqual(TEXT("Default playback increments the default count"), Data.CompletionCounts.FindRef(R.Id()), int64(1));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeReplayPolicyTest, "IronicRPG.Narrative.Replay.CompletionAndReservation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeReplayPolicyTest::RunTest(const FString&)
{
	FReplayFixture R;
	TestFalse(TEXT("Replay defaults disabled"), GetDefault<UDialogue>()->bAllowReplay);
	TestTrue(TEXT("First request accepted"), R.F.Trigger->TryStartDialogue(R.F.Controller));
	TestFalse(TEXT("Acceptance does not count as completion"), R.Progress->HasCompletedDialogue(R.Id()));
	APlayerController* OtherController = R.F.World->SpawnActor<APlayerController>();
	TStrongObjectPtr<UNarrativeSystemComponent> Other(NewObject<UNarrativeSystemComponent>(OtherController));
	OtherController->AddInstanceComponent(Other.Get());
	Other->RegisterComponent();
	TestFalse(TEXT("Other caller cannot concurrently accept the same once-only dialogue"), Other->BeginDialogue(UNarrativeRuntimeOnceDialogue::StaticClass()));
	R.F.Playback.Component->StopDialogue();
	TestFalse(TEXT("Cancellation does not mark completion"), R.Progress->HasCompletedDialogue(R.Id()));
	TestTrue(TEXT("Cancellation releases reservation for another caller"), Other->BeginDialogue(UNarrativeRuntimeOnceDialogue::StaticClass()));
	Other->AdvanceDialogue();
	TestTrue(TEXT("Normal completion records history"), R.Progress->HasCompletedDialogue(R.Id()));
	TestFalse(TEXT("Different trigger caller cannot replay completed content"), R.F.Trigger->TryStartDialogue(R.F.Controller));
	TestTrue(TEXT("Rejection has a completion diagnostic"), R.F.Playback.Component->LastDiagnostic.Contains(TEXT("already completed")));
	TestTrue(TEXT("Explicit reset removes completion"), R.Progress->ResetDialogueCompletion(R.Id()));
	bool bVisibleInsideEnded = false;
	R.F.Playback.Observer->OnEnded = [&]() { bVisibleInsideEnded = R.Progress->HasCompletedDialogue(R.Id()); };
	TestTrue(TEXT("Reset allows first caller again"), R.F.Trigger->TryStartDialogue(R.F.Controller));
	R.F.Playback.Component->AdvanceDialogue();
	TestTrue(TEXT("History is visible before OnDialogueEnded"), bVisibleInsideEnded);
	R.F.Playback.Observer->OnEnded = nullptr;
	for (int32 Index = 0; Index < 2; ++Index)
	{
		TestTrue(TEXT("Allow Replay bypasses completion restriction"), Other->BeginDialogue(UNarrativeRuntimeReplayableDialogue::StaticClass()));
		Other->AdvanceDialogue();
	}
	TestEqual(TEXT("Each normal replay increments count"), R.Progress->GetDialogueCompletionCount(R.Id()), int64(3));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeReplayLoadTest, "IronicRPG.Narrative.Replay.LoadAndNewGameIsolation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeReplayLoadTest::RunTest(const FString&)
{
	FReplayFixture R;
	const FGuid OtherId = FGuid::NewGuid();
	R.Progress->RecordCompletion(OtherId, R.Progress->GetProgressRevision());
	FInstancedStruct SlotA;
	R.Progress->SaveDataTo(SlotA);
	TestTrue(TEXT("Start before load"), R.F.Trigger->TryStartDialogue(R.F.Controller));
	const uint64 OldRevision = R.Progress->GetProgressRevision();
	bool bLoadCompletedAfterCancellation = false;
	R.Progress->OnLoadComplete().AddLambda([&]()
	{
		bLoadCompletedAfterCancellation = !R.F.Playback.Component->IsDialogueActive() && R.Progress->IsReadyForDialogue();
	});
	APlayerController* OtherController = R.F.World->SpawnActor<APlayerController>();
	TStrongObjectPtr<UNarrativeSystemComponent> Reentrant(NewObject<UNarrativeSystemComponent>(OtherController));
	bool bReentrantAccepted = false;
	R.F.Playback.Observer->OnEnded = [&]() { bReentrantAccepted = Reentrant->BeginDialogue(UNarrativeRuntimeOnceDialogue::StaticClass()); };
	R.Progress->LoadDataFrom(FInstancedStruct());
	TestFalse(TEXT("Load cancels old accepted dialogue"), R.F.Playback.Component->IsDialogueActive());
	TestEqual(TEXT("Load cancellation is reported"), R.F.Playback.Observer->LastReason, ENarrativeEndReason::Cancelled);
	TestFalse(TEXT("Begin from cancellation callback is blocked during progress replacement"), bReentrantAccepted);
	TestTrue(TEXT("Provider completion is published after cancellation and replacement"), bLoadCompletedAfterCancellation);
	TestFalse(TEXT("Old save without module clears previous history"), R.Progress->HasCompletedDialogue(OtherId));
	R.Progress->RecordCompletion(R.Id(), OldRevision);
	TestFalse(TEXT("Old request revision cannot stamp the new slot"), R.Progress->HasCompletedDialogue(R.Id()));
	R.F.Playback.Observer->OnEnded = nullptr;
	TestTrue(TEXT("New context can play after load"), R.F.Trigger->TryStartDialogue(R.F.Controller));
	R.F.Playback.Component->AdvanceDialogue();
	TestTrue(TEXT("New context records its completion"), R.Progress->HasCompletedDialogue(R.Id()));
	R.Progress->LoadDataFrom(SlotA);
	TestFalse(TEXT("Loading another slot replaces instead of merging history"), R.Progress->HasCompletedDialogue(R.Id()));
	TestTrue(TEXT("Loaded slot's own history is restored"), R.Progress->HasCompletedDialogue(OtherId));
	TestTrue(TEXT("Start before explicit new-game reset"), R.F.Trigger->TryStartDialogue(R.F.Controller));
	R.Progress->ResetAllDialogueCompletions();
	TestFalse(TEXT("New-game reset cancels previous context"), R.F.Playback.Component->IsDialogueActive());
	TestFalse(TEXT("New-game reset clears all history"), R.Progress->HasCompletedDialogue(OtherId));
	R.Progress->OnLoadComplete().Clear();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeReplaySaveTest, "IronicRPG.Narrative.Replay.SaveEnvelopeAndWorldIsolation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeReplaySaveTest::RunTest(const FString&)
{
	FReplayFixture First;
	First.Progress->RecordCompletion(First.Id(), First.Progress->GetProgressRevision());
	First.Progress->RecordCompletion(First.Id(), First.Progress->GetProgressRevision());
	TestTrue(TEXT("Progress is an existing SaveSystem provider"), First.Progress->GetClass()->ImplementsInterface(USaveable::StaticClass()));
	TStrongObjectPtr<URPGSaveGame> Save(NewObject<URPGSaveGame>());
	FInstancedStruct Module;
	First.Progress->SaveDataTo(Module);
	Save->SaveModules.Add(First.Progress->GetSaveModuleType(), Module);
	TArray<uint8> Bytes;
	if (!TestTrue(TEXT("Real save envelope serializes"), UGameplayStatics::SaveGameToMemory(Save.Get(), Bytes))) { return false; }
	TStrongObjectPtr<URPGSaveGame> Loaded(Cast<URPGSaveGame>(UGameplayStatics::LoadGameFromMemory(Bytes)));
	if (!TestNotNull(TEXT("Real save envelope deserializes"), Loaded.Get())) { return false; }
	{
		FReplayFixture Second;
		TestFalse(TEXT("Independent GameInstance starts with independent history"), Second.Progress->HasCompletedDialogue(First.Id()));
		Second.Progress->LoadDataFrom(Loaded->SaveModules.FindRef(Second.Progress->GetSaveModuleType()));
		TestTrue(TEXT("Completed GUID set survives actual serialization"), Second.Progress->HasCompletedDialogue(First.Id()));
		TestEqual(TEXT("Actual save serialization preserves completion count"), Second.Progress->GetDialogueCompletionCount(First.Id()), int64(2));
		TestFalse(TEXT("Loaded completion blocks playback"), Second.F.Trigger->TryStartDialogue(Second.F.Controller));
	}
	{
		FOverlapFixture OtherWorld;
		OtherWorld.World->SetGameInstance(First.GameInstance.Get());
		TestFalse(TEXT("Another Controller/world sharing the same GameInstance shares completion"),
			OtherWorld.Playback.Component->BeginDialogue(UNarrativeRuntimeOnceDialogue::StaticClass()));
		OtherWorld.World->SetGameInstance(nullptr);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeReplayFailureTest, "IronicRPG.Narrative.Replay.FailureAndImmediateCompletion",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeReplayFailureTest::RunTest(const FString&)
{
	TStrongObjectPtr<UNarrativeSystemComponent> NoWorld(NewObject<UNarrativeSystemComponent>());
	TestFalse(TEXT("Missing GameInstance cannot silently bypass replay protection"), NoWorld->BeginDialogue(UNarrativeRuntimeOnceDialogue::StaticClass()));
	TestTrue(TEXT("Missing progress has a diagnostic"), NoWorld->LastDiagnostic.Contains(TEXT("GameInstance")));
	FReplayFixture R;
	UNarrativeRuntimeNode* Line = R.F.Playback.Graph->EntryNode->OutputPins[0]->Connection->Parent;
	auto* Info = NewObject<UNarrativeSetVariablesNodeInfo>();
	FNarrativeVariableAssignment Invalid;
	Invalid.VariableName = TEXT("MissingReplayVariable");
	Invalid.Value.AddProperty(TEXT("Value"), EPropertyBagPropertyType::Int32);
	Info->VariableAssignments.Add(Invalid);
	R.F.Playback.Link(R.F.Playback.Graph->EntryNode, R.F.Playback.Node(Info));
	TestTrue(TEXT("Request accepted before execution failure"), R.F.Trigger->TryStartDialogue(R.F.Controller));
	TestEqual(TEXT("Invalid variable causes runtime failure"), R.F.Playback.Observer->LastReason, ENarrativeEndReason::Failed);
	TestFalse(TEXT("Failure does not count as completion"), R.Progress->HasCompletedDialogue(R.Id()));
	R.F.Playback.Link(R.F.Playback.Graph->EntryNode, Line);
	R.F.Playback.Observer->bAdvanceInCallback = true;
	TestTrue(TEXT("Failure releases reservation and allows retry"), R.F.Trigger->TryStartDialogue(R.F.Controller));
	TestFalse(TEXT("Immediate completion is already idle when Begin returns"), R.F.Playback.Component->IsDialogueActive());
	TestTrue(TEXT("Immediate completion still records history"), R.Progress->HasCompletedDialogue(R.Id()));
	TestFalse(TEXT("Immediate completion cannot replay"), R.F.Trigger->TryStartDialogue(R.F.Controller));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeCompletionCountMigrationTest, "IronicRPG.Narrative.Replay.CompletionCountMigration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeCompletionCountMigrationTest::RunTest(const FString&)
{
	FReplayFixture R;
	const FGuid LegacyId = FGuid::NewGuid();
	const FGuid ZeroId = FGuid::NewGuid();
	const FGuid NegativeId = FGuid::NewGuid();
	FDialogueProgressSaveData Data;
	Data.CompletedDialogues = { LegacyId, R.Id(), ZeroId, FGuid() };
	Data.CompletionCounts.Add(R.Id(), 7);
	Data.CompletionCounts.Add(ZeroId, 0);
	Data.CompletionCounts.Add(NegativeId, -1);
	Data.CompletionCounts.Add(FGuid(), 9);
	TStrongObjectPtr<URPGSaveGame> Save(NewObject<URPGSaveGame>());
	Save->SaveModules.Add(R.Progress->GetSaveModuleType(), FInstancedStruct::Make<FDialogueProgressSaveData>(Data));
	TArray<uint8> Bytes;
	if (!TestTrue(TEXT("Legacy envelope serializes"), UGameplayStatics::SaveGameToMemory(Save.Get(), Bytes))) { return false; }
	TStrongObjectPtr<URPGSaveGame> Loaded(Cast<URPGSaveGame>(UGameplayStatics::LoadGameFromMemory(Bytes)));
	if (!TestNotNull(TEXT("Legacy envelope reloads"), Loaded.Get())) { return false; }
	const FInstancedStruct Module = Loaded->SaveModules.FindRef(R.Progress->GetSaveModuleType());
	R.Progress->LoadDataFrom(Module);
	TestEqual(TEXT("Legacy completed entry becomes one"), R.Progress->GetDialogueCompletionCount(LegacyId), int64(1));
	TestEqual(TEXT("Explicit count takes priority over legacy membership"), R.Progress->GetDialogueCompletionCount(R.Id()), int64(7));
	TestFalse(TEXT("Explicit zero is not resurrected by legacy membership"), R.Progress->HasCompletedDialogue(ZeroId));
	TestEqual(TEXT("Invalid negative count normalizes to zero"), R.Progress->GetDialogueCompletionCount(NegativeId), int64(0));
	TestEqual(TEXT("Invalid identity returns zero"), R.Progress->GetDialogueCompletionCount(FGuid()), int64(0));
	R.Progress->LoadDataFrom(Module);
	TestEqual(TEXT("Loading does not increment or merge counts"), R.Progress->GetDialogueCompletionCount(R.Id()), int64(7));
	FInstancedStruct Resaved;
	R.Progress->SaveDataTo(Resaved);
	TestTrue(TEXT("New saves do not repopulate legacy set"), Resaved.Get<FDialogueProgressSaveData>().CompletedDialogues.IsEmpty());
	TestTrue(TEXT("Reset removes count"), R.Progress->ResetDialogueCompletion(R.Id()));
	TestEqual(TEXT("Reset count is zero"), R.Progress->GetDialogueCompletionCount(R.Id()), int64(0));
	Data.CompletionCounts.Reset();
	Data.CompletedDialogues.Reset();
	Data.CompletionCounts.Add(R.Id(), MAX_int64);
	R.Progress->LoadDataFrom(FInstancedStruct::Make<FDialogueProgressSaveData>(Data));
	R.Progress->RecordCompletion(R.Id(), R.Progress->GetProgressRevision());
	TestEqual(TEXT("Count saturates instead of overflowing"), R.Progress->GetDialogueCompletionCount(R.Id()), MAX_int64);
	R.Progress->ResetAllDialogueCompletions();
	TestEqual(TEXT("Reset all clears count"), R.Progress->GetDialogueCompletionCount(R.Id()), int64(0));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeSubsystemQueriesTest, "IronicRPG.Narrative.Subsystem.BlueprintQueriesAndRename",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeSubsystemQueriesTest::RunTest(const FString&)
{
	FReplayFixture R;
	const FCoreRedirectObjectName OldName(TEXT("/Script/NarrativeSystemRuntime.DialogueProgressSubsystem"));
	const FCoreRedirectObjectName Redirected = FCoreRedirects::GetRedirectedName(ECoreRedirectFlags::Type_Class, OldName);
	TestEqual(TEXT("Old subsystem class redirects to the new class"), Redirected.ToString(),
		FString(TEXT("/Script/NarrativeSystemRuntime.DialogueSubsystem")));
	FSoftClassPath LegacyClass(TEXT("/Script/NarrativeSystemRuntime.DialogueProgressSubsystem"));
	LegacyClass.FixupCoreRedirects();
	TestEqual(TEXT("Legacy class reference loads after engine redirect fixup"), LegacyClass.TryLoadClass<UObject>(), UDialogueSubsystem::StaticClass());
	for (FName Name : { FName(TEXT("GetDialogueCompletionCount")), FName(TEXT("GetDialogueCompletionCountForClass")),
		FName(TEXT("HasCompletedDialogue")), FName(TEXT("HasCompletedDialogueForClass")) })
	{
		const UFunction* Function = UDialogueSubsystem::StaticClass()->FindFunctionByName(Name);
		TestTrue(TEXT("Completion queries are exposed as Blueprint pure functions"), Function && Function->HasAllFunctionFlags(FUNC_BlueprintPure));
	}
	TestEqual(TEXT("No completion for selected class"), R.Progress->GetDialogueCompletionCountForClass(UNarrativeRuntimeOnceDialogue::StaticClass()), int64(0));
	TestFalse(TEXT("Selected class has not completed"), R.Progress->HasCompletedDialogueForClass(UNarrativeRuntimeOnceDialogue::StaticClass()));
	TestTrue(TEXT("Real playback starts"), R.F.Trigger->TryStartDialogue(R.F.Controller));
	R.F.Playback.Component->AdvanceDialogue();
	TestEqual(TEXT("Selected class queries the shared completed count"),
		R.Progress->GetDialogueCompletionCountForClass(UNarrativeRuntimeOnceDialogue::StaticClass()), int64(1));
	TestTrue(TEXT("Selected class has completed"), R.Progress->HasCompletedDialogueForClass(UNarrativeRuntimeOnceDialogue::StaticClass()));
	TestEqual(TEXT("Null class returns zero"), R.Progress->GetDialogueCompletionCountForClass(nullptr), int64(0));
	TestFalse(TEXT("Null class is not completed"), R.Progress->HasCompletedDialogueForClass(nullptr));
	TestEqual(TEXT("Class without identity returns zero"), R.Progress->GetDialogueCompletionCountForClass(UDialogue::StaticClass()), int64(0));
	TestEqual(TEXT("Save module identity is unchanged"), R.Progress->GetSaveModuleType(), FName(TEXT("DialogueProgressSaveData")));
	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeScenePointsTest, "IronicRPG.Narrative.Points.AssignmentAndTeleport",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeScenePointsTest::RunTest(const FString&)
{
	const FCoreRedirectObjectName OldProperty(TEXT("/Script/NarrativeSystemRuntime.DialogueTrigger.CompanionStartPoints"));
	const FCoreRedirectObjectName NewProperty = FCoreRedirects::GetRedirectedName(ECoreRedirectFlags::Type_Property, OldProperty);
	TestEqual(TEXT("Existing party point bindings redirect to PartyStartPoints"), NewProperty.ToString(),
		FCoreRedirectObjectName(TEXT("/Script/NarrativeSystemRuntime.DialogueTrigger.PartyStartPoints")).ToString());

	FOverlapFixture F;
	F.Trigger->SetActorLocationAndRotation(FVector(300, 200, 100), FRotator(0, 90, 0));
	for (int32 I = 0; I < 4; ++I)
	{
		FDialogueScenePoint& Point = F.Trigger->Points.AddDefaulted_GetRef();
		Point.PointName = FName(*FString::Printf(TEXT("Slot%d"), I));
		Point.RelativeTransform = FTransform(FRotator(0, I * 20, 0), FVector(I * 150, 0, 0));
	}
	F.Trigger->PlayerStartPoint = TEXT("Slot0");
	F.Trigger->PartyStartPoints = { TEXT("Slot2"), TEXT("Slot3") };
	APawn* Named = F.CreatePawn();
	APawn* Extra = F.CreatePawn();
	FDialogueSpeakerBinding Binding;
	Binding.SpeakerGuid = FGuid::NewGuid();
	Binding.Actor = Named;
	Binding.StartPoint = TEXT("Slot1");
	F.Trigger->SpeakerBindings.Add(Binding);
	const FDialogueStartContext Context = F.Trigger->BuildStartContext(F.Controller, { F.Pawn, Named, Extra, Extra });
	TestEqual(TEXT("Player, explicit actor and remaining party member each assigned once"), Context.Placements.Num(), 3);
	FTransform PlayerPoint;
	TestTrue(TEXT("Named point resolves"), F.Trigger->TryGetPointTransform(TEXT("Slot0"), PlayerPoint));
	TestTrue(TEXT("Relative point uses Trigger transform"), PlayerPoint.GetLocation().Equals(F.Trigger->GetActorLocation()));
	TestTrue(TEXT("Accepted request"), F.Playback.Component->BeginDialogueWithContext(UNarrativeRuntimeTestDialogue::StaticClass(), Context));
	TestTrue(TEXT("Player teleported before first presentation"), F.Pawn->GetActorLocation().Equals(PlayerPoint.GetLocation()));
	TestTrue(TEXT("Player control rotation matches point yaw"), F.Controller->GetControlRotation().Equals(FRotator(0, 90, 0), 0.01f));
	TestTrue(TEXT("Explicit actor gets its own point"), Named->GetActorLocation().Equals(Context.Points[TEXT("Slot1")].GetLocation()));
	TestTrue(TEXT("Unbound party fills first generic slot"), Extra->GetActorLocation().Equals(Context.Points[TEXT("Slot2")].GetLocation()));
	F.Trigger->SetActorLocation(FVector(999, 999, 999));
	FTransform Snapshot;
	TestTrue(TEXT("Session exposes point"), F.Playback.Component->TryGetDialoguePointTransform(TEXT("Slot0"), Snapshot));
	TestTrue(TEXT("Session point is a snapshot"), Snapshot.Equals(PlayerPoint));
	F.Pawn->SetActorLocation(FVector(-1000, 0, 0));
	TestFalse(TEXT("Busy request rejected"), F.Playback.Component->BeginDialogueWithContext(UNarrativeRuntimeTestDialogue::StaticClass(), Context));
	TestTrue(TEXT("Rejected request cannot teleport"), F.Pawn->GetActorLocation().Equals(FVector(-1000, 0, 0)));
	F.Playback.Component->StopDialogue();
	TestFalse(TEXT("Ended session clears point lookup"), F.Playback.Component->TryGetDialoguePointTransform(TEXT("Slot0"), Snapshot));
	TestTrue(TEXT("Cancel does not return actors"), Extra->GetActorLocation().Equals(Context.Points[TEXT("Slot2")].GetLocation()));
	const FDialogueScenePoint Duplicate = F.Trigger->Points[0];
	F.Trigger->Points.Add(Duplicate);
	TestFalse(TEXT("Duplicate key cannot resolve ambiguously"), F.Trigger->TryGetPointTransform(TEXT("Slot0"), Snapshot));
	TestFalse(TEXT("Missing point reports false"), F.Trigger->TryGetPointTransform(TEXT("Missing"), Snapshot));
	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativePointRotationTest, "IronicRPG.Narrative.Points.RotationModes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativePointRotationTest::RunTest(const FString&)
{
	FOverlapFixture F;
	F.Trigger->SetActorRotation(FRotator(10, 65, 5));
	F.Trigger->Points.AddDefaulted();
	FDialogueScenePoint& Point = F.Trigger->Points[0];
	Point.PointName = TEXT("Player");
	Point.RelativeTransform = FTransform(FRotator(25, 35, 15), FVector(100, 50, 20), FVector(2));
	F.Trigger->PlayerStartPoint = Point.PointName;
	F.Pawn->SetActorScale3D(FVector(1.2));
	for (EDialoguePointRotationMode Mode : { EDialoguePointRotationMode::YawOnly, EDialoguePointRotationMode::FullRotation })
	{
		Point.RotationMode = Mode;
		const FDialogueStartContext Context = F.Trigger->BuildStartContext(F.Controller, {});
		if (!TestEqual(TEXT("One player placement"), Context.Placements.Num(), 1)) { return false; }
		TestEqual(TEXT("Authored mode reaches placement snapshot"), Context.Placements[0].RotationMode, Mode);
		const FRotator WorldRotation = Context.Placements[0].WorldTransform.Rotator();
		const FRotator Expected = Mode == EDialoguePointRotationMode::FullRotation ? WorldRotation : FRotator(0, WorldRotation.Yaw, 0);
		TestTrue(TEXT("Playback accepted"), F.Playback.Component->BeginDialogueWithContext(UNarrativeRuntimeTestDialogue::StaticClass(), Context));
		TestTrue(TEXT("Pawn orientation follows selected mode"), F.Pawn->GetActorRotation().Equals(Expected, 0.01f));
		TestTrue(TEXT("Controller orientation follows selected mode"), F.Controller->GetControlRotation().Equals(Expected, 0.01f));
		TestTrue(TEXT("Point scale does not resize the pawn"), F.Pawn->GetActorScale3D().Equals(FVector(1.2)));
		F.Playback.Component->StopDialogue();
	}
	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeFreeAutoTest, "IronicRPG.Narrative.Interaction.FreeAutoAndStaleCallbacks",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeFreeAutoTest::RunTest(const FString&)
{
	TGuardValue<uint64> FrameScope(GFrameCounter, GFrameCounter);
	FOverlapFixture F;
	auto* Defaults = GetMutableDefault<UNarrativeRuntimeTestDialogue>();
	TGuardValue<EDialogueInteractionMode> Mode(Defaults->DefaultInteractionMode, EDialogueInteractionMode::FreeMovement);
	F.Playback.Graph->Nodes.Reset();
	F.Playback.Graph->EntryNode = F.Playback.Node(nullptr);
	auto* First = F.Playback.Line(TEXT("a"));
	auto* Second = F.Playback.Line(TEXT("b"));
	CastChecked<UNarrativeDialogueNodeInfo>(First->NodeInfo)->DialogueLine.AutoAdvanceDuration = 0.1f;
	CastChecked<UNarrativeDialogueNodeInfo>(Second->NodeInfo)->DialogueLine.AutoAdvanceDuration = 0.1f;
	F.Playback.Link(F.Playback.Graph->EntryNode, First);
	F.Playback.Link(First, Second);
	FDialogueStartContext Context;
	auto& Placement = Context.Placements.AddDefaulted_GetRef();
	Placement.Actor = F.Pawn;
	Placement.WorldTransform = FTransform(FVector(700, 800, 900));
	const FVector Before = F.Pawn->GetActorLocation();
	F.Playback.Component->bEnableDialogueCamera = true;
	TestTrue(TEXT("Free request accepted"), F.Playback.Component->BeginDialogueWithContext(UNarrativeRuntimeTestDialogue::StaticClass(), Context));
	TestTrue(TEXT("Free entry leaves position unchanged"), F.Pawn->GetActorLocation().Equals(Before));
	TestNull(TEXT("Free entry never creates dialogue director"), F.Playback.Component->GetCameraDirector());
	TestEqual(TEXT("Free forces auto"), F.Playback.Component->GetAdvanceMode(), EDialogueAdvanceMode::Auto);
	const int64 Old = F.Playback.Component->GetLinePresentationToken();
	TestTrue(TEXT("Presenter claims text and voice"), F.Playback.Component->BeginLinePresentation(Old, true, true));
	for (int I=0; I<20; ++I) { ++GFrameCounter; F.World->Tick(LEVELTICK_All, 0.05f); }
	TestEqual(TEXT("Unfinished presentation blocks auto"), F.Playback.Observer->LineCount, 1);
	F.Playback.Component->ReportLineTextCompleted(Old);
	F.Playback.Component->ReportLineVoiceCompleted(Old);
	for (int I=0; I<15; ++I) { ++GFrameCounter; F.World->Tick(LEVELTICK_All, 0.05f); }
	TestEqual(TEXT("Auto advances using ordinary entry"), F.Playback.Observer->LineCount, 2);
	const int64 Next = F.Playback.Component->GetLinePresentationToken();
	TestNotEqual(TEXT("Each line has a distinct token"), Old, Next);
	F.Playback.Component->BeginLinePresentation(Next, true, false);
	F.Playback.Component->ReportLineTextCompleted(Old);
	for (int I=0; I<20; ++I) { ++GFrameCounter; F.World->Tick(LEVELTICK_All, 0.05f); }
	TestTrue(TEXT("Old callbacks cannot complete new line"), F.Playback.Component->IsDialogueActive());
	F.Playback.Component->StopDialogue();
	for (int I=0; I<20; ++I) { ++GFrameCounter; F.World->Tick(LEVELTICK_All, 0.05f); }
	TestEqual(TEXT("Cancel produces only one terminal event"), F.Playback.Observer->EndCount, 1);
	TestTrue(TEXT("New request after cancel"), F.Playback.Component->BeginDialogueWithContext(UNarrativeRuntimeTestDialogue::StaticClass(), Context));
	F.Playback.Component->BeginLinePresentation(F.Playback.Component->GetLinePresentationToken(), true, true);
	for (int I=0; I<1500; ++I) { ++GFrameCounter; F.World->Tick(LEVELTICK_All, 0.05f); }
	TestFalse(TEXT("Missing presenter callbacks eventually use bounded fallback"), F.Playback.Component->IsDialogueActive());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeModeNodeTest, "IronicRPG.Narrative.Interaction.ModeNodeAndOptions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeModeNodeTest::RunTest(const FString&)
{
	TGuardValue<uint64> FrameScope(GFrameCounter, GFrameCounter);
	FOverlapFixture F;
	auto* Defaults = GetMutableDefault<UNarrativeRuntimeTestDialogue>();
	TGuardValue<EDialogueInteractionMode> Mode(Defaults->DefaultInteractionMode, EDialogueInteractionMode::FreeMovement);
	auto* OptionsInfo = NewObject<UNarrativePlayerOptionsNodeInfo>();
	OptionsInfo->Options.AddDefaulted();
	auto* Options = F.Playback.Node(OptionsInfo);
	auto* SwitchInfo = NewObject<UNarrativeInteractionModeNodeInfo>();
	SwitchInfo->InteractionMode = EDialogueInteractionMode::FreeMovement;
	auto* Switch = F.Playback.Node(SwitchInfo);
	auto* Line = F.Playback.Line(TEXT("continue"));
	F.Playback.Link(F.Playback.Graph->EntryNode, Options);
	F.Playback.Link(Options, Switch);
	F.Playback.Link(Switch, Line);
	TestTrue(TEXT("Begin free options"), F.Playback.Begin());
	TestEqual(TEXT("Options temporarily focus"), F.Playback.Component->GetInteractionMode(), EDialogueInteractionMode::Focused);
	for(int I=0; I<40; ++I) { ++GFrameCounter; F.World->Tick(LEVELTICK_All, 0.05f); }
	TestEqual(TEXT("Auto cannot select an option"), F.Playback.Component->GetPlaybackState(), ENarrativePlaybackState::WaitingForOption);
	TestTrue(TEXT("Select explicitly"), F.Playback.Component->SelectOption(OptionsInfo->Options[0].OptionGuid));
	TestEqual(TEXT("After options mode restored"), F.Playback.Component->GetInteractionMode(), EDialogueInteractionMode::FreeMovement);
	F.Playback.Component->SetInteractionMode(EDialogueInteractionMode::Focused);
	F.Playback.Component->SetAdvanceMode(EDialogueAdvanceMode::Manual);
	TestEqual(TEXT("Focused allows manual"), F.Playback.Component->GetAdvanceMode(), EDialogueAdvanceMode::Manual);
	for(int I=0; I<80; ++I) { ++GFrameCounter; F.World->Tick(LEVELTICK_All, 0.05f); }
	TestTrue(TEXT("Manual remains waiting"), F.Playback.Component->IsDialogueActive());
	F.Playback.Component->SetAdvanceMode(EDialogueAdvanceMode::Auto);
	for(int I=0; I<40; ++I) { ++GFrameCounter; F.World->Tick(LEVELTICK_All, 0.05f); }
	TestFalse(TEXT("Focused auto shares same completion"), F.Playback.Component->IsDialogueActive());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeFocusedUIControlTest, "IronicRPG.Narrative.Interaction.FocusedUIControlLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeFocusedUIControlTest::RunTest(const FString&)
{
	FOverlapFixture F(ARPGPlayerController::StaticClass());
	auto* Controller = CastChecked<ARPGPlayerController>(F.Controller);
	// The request interface needs its owner, not a root layout or an active input mapping fixture.
	auto* UI = NewObject<UUIControlComponent>(Controller);
	Controller->AddInstanceComponent(UI);
	const auto* FocusedProperty = FindFProperty<FClassProperty>(UNarrativeSystemComponent::StaticClass(), TEXT("DefaultDialogueWidgetClass"));
	const auto* FreeProperty = FindFProperty<FClassProperty>(UNarrativeSystemComponent::StaticClass(), TEXT("DefaultFreeMovementDialogueWidgetClass"));
	TestEqual(TEXT("Focused authoring accepts only WidgetBase classes"), FocusedProperty->MetaClass.Get(), UWidgetBase::StaticClass());
	const auto* FocusedMap = FindFProperty<FMapProperty>(UNarrativeSystemComponent::StaticClass(), TEXT("DialogueWidgetClassOverrides"));
	TestEqual(TEXT("Focused override classes are also restricted"), CastFieldChecked<FClassProperty>(FocusedMap->ValueProp)->MetaClass.Get(),
		UWidgetBase::StaticClass());
	const UFunction* TypedLookup = UNarrativeSystemComponent::StaticClass()->FindFunctionByName(TEXT("ResolveFocusedDialogueWidgetClass"));
	TestEqual(TEXT("Blueprint can connect the Focused return type to PushWidget"),
		CastFieldChecked<FClassProperty>(TypedLookup->GetReturnProperty())->MetaClass.Get(), UWidgetBase::StaticClass());
	TestEqual(TEXT("FreeMovement authoring accepts ordinary widgets"), FreeProperty->MetaClass.Get(), UUserWidget::StaticClass());
	TestFalse(TEXT("The FreeMovement test widget needs no page inheritance"), UNarrativeRuntimeFreeWidget::StaticClass()->IsChildOf<UWidgetBase>());
	TestFalse(TEXT("Invalid requests do not start UI control"), F.Playback.Component->BeginDialogue(nullptr));
	for (ERPGControlMode Previous : { ERPGControlMode::Gameplay, ERPGControlMode::Mixed, ERPGControlMode::UI })
	{
		Controller->SetControlMode(Previous);
		TestTrue(TEXT("Focused dialogue starts"), F.Playback.Begin());
		TestEqual(TEXT("Focused enters UI through UIComponent"), Controller->GetControlMode(), ERPGControlMode::UI);
		TestTrue(TEXT("Focused blocks gameplay even before a widget is created"), UI->IsGameplayInputBlocked());
		TestTrue(TEXT("Normal completion advances"), F.Playback.Component->AdvanceDialogue());
		TestEqual(TEXT("Normal completion restores the exact previous mode"), Controller->GetControlMode(), Previous);
	}
	Controller->SetControlMode(ERPGControlMode::Mixed);
	TestTrue(TEXT("Begin before cancellation"), F.Playback.Begin());
	F.Playback.Component->StopDialogue();
	TestEqual(TEXT("Cancellation restores Mixed"), Controller->GetControlMode(), ERPGControlMode::Mixed);
	TestFalse(TEXT("Cancellation releases its input block"), UI->IsGameplayInputBlocked());

	UNarrativeRuntimeNode* OriginalFirst = F.Playback.Graph->EntryNode->OutputPins[0]->Connection->Parent;
	auto* InvalidBranch = NewObject<UNarrativeBranchNodeInfo>();
	InvalidBranch->ImplementationType = EConditionImplementationType::CIT_ConditionFunction;
	InvalidBranch->CallableBindingName = TEXT("MissingFocusTestFunction");
	F.Playback.Link(F.Playback.Graph->EntryNode, F.Playback.Node(InvalidBranch, 2));
	TestTrue(TEXT("A runtime failure is still an accepted request"), F.Playback.Begin());
	TestEqual(TEXT("Invalid predicate fails playback"), F.Playback.Observer->LastReason, ENarrativeEndReason::Failed);
	TestEqual(TEXT("Failure restores the previous control mode"), Controller->GetControlMode(), ERPGControlMode::Mixed);
	F.Playback.Link(F.Playback.Graph->EntryNode, OriginalFirst);

	TStrongObjectPtr<UObject> MenuSource(NewObject<UNarrativeRuntimeObserver>());
	TestTrue(TEXT("Another source acquires UI"), UI->RequestUIControl(MenuSource.Get()));
	TestTrue(TEXT("Duplicate source request is idempotent"), UI->RequestUIControl(MenuSource.Get()));
	TestTrue(TEXT("Dialogue shares an existing request"), F.Playback.Begin());
	F.Playback.Component->StopDialogue();
	TestEqual(TEXT("Dialogue cannot restore another source's request"), Controller->GetControlMode(), ERPGControlMode::UI);
	UI->ReleaseUIControl(MenuSource.Get());
	TestEqual(TEXT("Last distinct source restores the original mode"), Controller->GetControlMode(), ERPGControlMode::Mixed);

	for (ERPGControlMode External : { ERPGControlMode::Gameplay, ERPGControlMode::UI })
	{
		Controller->SetControlMode(ERPGControlMode::Mixed);
		TestTrue(TEXT("Begin before external takeover"), F.Playback.Begin());
		Controller->SetControlMode(External);
		F.Playback.Component->StopDialogue();
		TestEqual(TEXT("A later external request is preserved, including UI to UI"), Controller->GetControlMode(), External);
	}
	Controller->SetControlMode(ERPGControlMode::Gameplay);
	F.Playback.Observer->OnControlMode = [&F](int32 Mode)
	{
		if (Mode == static_cast<int32>(ERPGControlMode::UI)) { F.Playback.Component->StopDialogue(); }
	};
	Controller->OnControlModeChanged.AddDynamic(F.Playback.Observer.Get(), &UNarrativeRuntimeObserver::ControlModeChanged);
	TestTrue(TEXT("Synchronous cancellation still accepts the original request"), F.Playback.Begin());
	TestFalse(TEXT("Mode listener cancellation leaves no dialogue"), F.Playback.Component->IsDialogueActive());
	TestEqual(TEXT("Synchronous cancellation cannot leak UI control"), Controller->GetControlMode(), ERPGControlMode::Gameplay);
	TestFalse(TEXT("Synchronous cancellation releases its input block"), UI->IsGameplayInputBlocked());
	Controller->OnControlModeChanged.RemoveDynamic(F.Playback.Observer.Get(), &UNarrativeRuntimeObserver::ControlModeChanged);
	F.Playback.Observer->OnControlMode = {};

	Controller->SetControlMode(ERPGControlMode::Mixed);
	TestTrue(TEXT("Begin before component destruction"), F.Playback.Begin());
	F.Playback.Component->DestroyComponent();
	TestEqual(TEXT("Narrative EndPlay restores its previous mode"), Controller->GetControlMode(), ERPGControlMode::Mixed);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeOptionsUIControlTest, "IronicRPG.Narrative.Interaction.OptionsUIControlRestore",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeOptionsUIControlTest::RunTest(const FString&)
{
	FOverlapFixture F(ARPGPlayerController::StaticClass());
	auto* Controller = CastChecked<ARPGPlayerController>(F.Controller);
	auto* UI = NewObject<UUIControlComponent>(Controller);
	Controller->AddInstanceComponent(UI);
	Controller->SetControlMode(ERPGControlMode::Mixed);
	TGuardValue<EDialogueInteractionMode> Mode(F.Playback.Defaults->DefaultInteractionMode, EDialogueInteractionMode::FreeMovement);
	auto* OptionsInfo = NewObject<UNarrativePlayerOptionsNodeInfo>();
	OptionsInfo->Options.AddDefaulted();
	auto* Options = F.Playback.Node(OptionsInfo);
	auto* Line = F.Playback.Line(TEXT("free movement after options"));
	F.Playback.Link(F.Playback.Graph->EntryNode, Options);
	F.Playback.Link(Options, Line);
	TestTrue(TEXT("Free dialogue starts with focused options"), F.Playback.Begin());
	TestEqual(TEXT("Options temporarily enter UI"), Controller->GetControlMode(), ERPGControlMode::UI);
	TestTrue(TEXT("Selecting options returns to the free line"), F.Playback.Component->SelectOption(OptionsInfo->Options[0].OptionGuid));
	TestEqual(TEXT("Leaving options restores the previous control mode"), Controller->GetControlMode(), ERPGControlMode::Mixed);
	TestFalse(TEXT("FreeMovement has no dialogue input block"), UI->IsGameplayInputBlocked());
	const int64 Token = F.Playback.Component->GetLinePresentationToken();
	F.Playback.Component->SetInteractionMode(EDialogueInteractionMode::Focused);
	TestEqual(TEXT("Explicit Focused switch enters UI"), Controller->GetControlMode(), ERPGControlMode::UI);
	F.Playback.Component->SetInteractionMode(EDialogueInteractionMode::FreeMovement);
	TestEqual(TEXT("Explicit FreeMovement switch restores Mixed"), Controller->GetControlMode(), ERPGControlMode::Mixed);
	TestEqual(TEXT("Input transitions do not restart the line"), F.Playback.Component->GetLinePresentationToken(), Token);
	TestTrue(TEXT("Free line completes normally"), F.Playback.Component->AdvanceDialogue());
	TestEqual(TEXT("Free completion leaves the restored mode"), Controller->GetControlMode(), ERPGControlMode::Mixed);
	return true;
}

#if WITH_EDITOR
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeDisabledPreviewTest, "IronicRPG.Narrative.EditorPreview.DisabledNodes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeDisabledPreviewTest::RunTest(const FString&)
{
	FFixture F;
	auto* SkippedLine = F.Line(TEXT("must not present"));
	auto* Variables = NewObject<UNarrativeSetVariablesNodeInfo>();
	FNarrativeVariableAssignment Assignment;
	Assignment.VariableName = TEXT("Score");
	Assignment.Value.AddProperty(TEXT("Value"), EPropertyBagPropertyType::Int32);
	Assignment.Value.SetValueInt32(TEXT("Value"), 99);
	Variables->VariableAssignments.Add(Assignment);
	auto* SetNode = F.Node(Variables);
	auto* Cutscene = F.Node(NewObject<UNarrativeCutsceneNodeInfo>());
	auto* ModeInfo = NewObject<UNarrativeInteractionModeNodeInfo>();
	ModeInfo->InteractionMode = EDialogueInteractionMode::FreeMovement;
	auto* Mode = F.Node(ModeInfo);
	auto* BranchInfo = NewObject<UNarrativeBranchNodeInfo>();
	BranchInfo->ImplementationType = EConditionImplementationType::CIT_ConditionFunction;
	BranchInfo->CallableBindingName = TEXT("MissingSkippedPredicate");
	BranchInfo->EditorResultOverride = ENarrativeBranchPreviewResult::ForceFalse;
	auto* Branch = F.Node(BranchInfo, 2);
	auto* OptionsInfo = NewObject<UNarrativePlayerOptionsNodeInfo>();
	OptionsInfo->Options.AddDefaulted(2);
	OptionsInfo->CallableBindingName = TEXT("MissingSkippedOptionPredicate");
	auto* Options = F.Node(OptionsInfo, 2);
	auto* End = F.Line(TEXT("output zero"));
	auto* Wrong = F.Line(TEXT("wrong output"));
	const TArray<UNarrativeRuntimeNode*> Path{ F.Graph->EntryNode, SkippedLine, SetNode, Cutscene, Mode, Branch, Options, End };
	for (int32 Index = 0; Index + 1 < Path.Num(); ++Index) { F.Link(Path[Index], Path[Index + 1]); }
	for (UNarrativeRuntimeNode* Node : { SkippedLine, SetNode, Cutscene, Mode, Branch, Options })
	{
		Node->NodeInfo->bEnabledInEditor = false;
		Node->OnNodeStarted.AddDynamic(F.Observer.Get(), &UNarrativeRuntimeObserver::NodeEvent);
		Node->OnNodeFinished.AddDynamic(F.Observer.Get(), &UNarrativeRuntimeObserver::NodeEvent);
	}
	F.Link(Branch, Wrong, 1);
	F.Link(Options, Wrong, 1);
	TestTrue(TEXT("Disabled behaviors are accepted"), F.Begin());
	TestEqual(TEXT("All disabled types bypass through zero"), F.Component->GetCurrentLine().DialogueText.ToString(), FString(TEXT("output zero")));
	TestEqual(TEXT("Only the enabled line is presented"), F.Observer->LineCount, 1);
	TestEqual(TEXT("Disabled options do not present or select"), F.Observer->OptionsCount, 0);
	const auto* Instance = CastChecked<UNarrativeRuntimeTestDialogue>(F.Component->GetActiveDialogue());
	TestEqual(TEXT("Disabled variable assignment does not run"), Instance->Score, 7);
	TestEqual(TEXT("Disabled dialogue events do not run"), Instance->Events.Num(), 1);
	TestEqual(TEXT("Disabled nodes do not invoke start/finish delegates"), F.Observer->NodeEventCount, 0);
	TestEqual(TEXT("Disabled mode node leaves Focused unchanged"), F.Component->GetInteractionMode(), EDialogueInteractionMode::Focused);
	F.Component->StopDialogue();
	SkippedLine->NodeInfo->bEnabledInEditor = true;
	TestTrue(TEXT("Re-enabling restores ordinary behavior"), F.Begin());
	TestEqual(TEXT("Enabled node emits its start delegate"), F.Observer->NodeEventCount, 1);
	F.Component->AdvanceDialogue();
	TestEqual(TEXT("Enabled node emits its finish delegate"), F.Observer->NodeEventCount, 2);
	F.Component->StopDialogue();
	SkippedLine->NodeInfo->bEnabledInEditor = false;
	Options->OutputPins[0]->Connection = nullptr;
	F.Link(F.Graph->EntryNode, Options);
	TestTrue(TEXT("Unconnected zero is still accepted"), F.Begin());
	TestEqual(TEXT("Disconnected zero completes instead of taking connected output one"), F.Observer->LastReason, ENarrativeEndReason::Completed);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeBranchPreviewTest, "IronicRPG.Narrative.EditorPreview.BranchResultOverride",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeBranchPreviewTest::RunTest(const FString&)
{
	FFixture F;
	auto* Info = NewObject<UNarrativeBranchNodeInfo>();
	Info->ImplementationType = EConditionImplementationType::CIT_ConditionFunction;
	Info->CallableBindingName = TEXT("MissingForcedCondition");
	Info->bInverse = true;
	auto* Branch = F.Node(Info, 2);
	F.Link(F.Graph->EntryNode, Branch);
	F.Link(Branch, F.Line(TEXT("true")), 0);
	F.Link(Branch, F.Line(TEXT("false")), 1);
	for (auto Result : { ENarrativeBranchPreviewResult::ForceTrue, ENarrativeBranchPreviewResult::ForceFalse })
	{
		Info->EditorResultOverride = Result;
		TestTrue(TEXT("Forced branch does not require a callable"), F.Begin());
		TestEqual(TEXT("Forced final result ignores inversion"), F.Component->GetCurrentLine().DialogueText.ToString(),
			FString(Result == ENarrativeBranchPreviewResult::ForceTrue ? TEXT("true") : TEXT("false")));
		F.Component->StopDialogue();
	}
	Info->EditorResultOverride = ENarrativeBranchPreviewResult::UseCondition;
	Info->ImplementationType = EConditionImplementationType::CIT_ConditionObject;
	Info->Condition = NewObject<UNarrativeRuntimeTrueCondition>(Info);
	TestTrue(TEXT("Original object configuration still works"), F.Begin());
	TestEqual(TEXT("Normal mode restores object inversion"), F.Component->GetCurrentLine().DialogueText.ToString(), FString(TEXT("false")));
	F.Component->StopDialogue();
	Info->bEnabledInEditor = false;
	Info->EditorResultOverride = ENarrativeBranchPreviewResult::ForceFalse;
	F.Link(Branch, Branch, 0);
	TestTrue(TEXT("Disabled immediate cycle is accepted but bounded"), F.Begin());
	TestEqual(TEXT("Bypass loops retain the immediate-node guard"), F.Observer->LastReason, ENarrativeEndReason::Failed);
	TestTrue(TEXT("Loop failure identifies the budget"), F.Component->LastDiagnostic.Contains(TEXT("1024")));
	return true;
}
#endif


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDialogueSubsystemLifecycleTest, "IronicRPG.Narrative.Subsystem.LifecycleNotifications",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDialogueSubsystemLifecycleTest::RunTest(const FString&)
{
	using namespace NarrativeRuntimeTests;
	FReplayFixture R;
	auto* Observer = R.F.Playback.Observer.Get();
	auto* Component = R.F.Playback.Component.Get();
	R.Progress->OnDialogueStarted.AddDynamic(Observer, &UNarrativeRuntimeObserver::PlaybackStarted);
	R.Progress->OnDialogueEnded.AddDynamic(Observer, &UNarrativeRuntimeObserver::PlaybackEnded);
	bool bStartBeforeNodes = false, bHistoryBeforeEnd = false;
	Observer->OnPlaybackStarted = [&](const FDialoguePlaybackInfo& Info)
	{
		bStartBeforeNodes = Component->IsDialogueActive() && Observer->LineCount == 0 && Info.Component == Component;
	};
	Observer->OnPlaybackEnded = [&](const FDialoguePlaybackInfo& Info, ENarrativeEndReason Reason)
	{
		if (Reason == ENarrativeEndReason::Completed)
		{ bHistoryBeforeEnd = !Info.Component->IsDialogueActive() && R.Progress->HasCompletedDialogue(Info.DialogueId); }
	};
	TestFalse(TEXT("Rejected class does not start"), Component->BeginDialogue(nullptr));
	TestEqual(TEXT("No notifications for rejection"), Observer->PlaybackStarts.Num(), 0);
	TestTrue(TEXT("Begin once-only dialogue"), R.F.Trigger->TryStartDialogue(R.F.Controller));
	TestTrue(TEXT("Start is initialized and precedes graph callbacks"), bStartBeforeNodes);
	TestFalse(TEXT("Busy request rejected"), Component->BeginDialogue(UNarrativeRuntimeOnceDialogue::StaticClass()));
	TestEqual(TEXT("Busy rejection is silent"), Observer->PlaybackStarts.Num(), 1);
	Component->AdvanceDialogue();
	TestEqual(TEXT("One end"), Observer->PlaybackEnds.Num(), 1);
	TestTrue(TEXT("Completion history is visible before subsystem notification"), bHistoryBeforeEnd);
	if (!TestTrue(TEXT("Paired events available"), Observer->PlaybackStarts.Num() == 1 && Observer->PlaybackEnds.Num() == 1)) { return false; }
	const auto First = Observer->PlaybackStarts[0];
	TestTrue(TEXT("Every playback has an identity"), First.PlaybackId.IsValid());
	TestEqual(TEXT("End matches start request"), Observer->PlaybackEnds[0].PlaybackId, First.PlaybackId);
	TestEqual(TEXT("Stable dialogue Id"), First.DialogueId, R.Id());
	TestEqual(TEXT("Class available after ActiveDialogue is cleared"), Observer->PlaybackEnds[0].DialogueClass.Get(),
		UNarrativeRuntimeOnceDialogue::StaticClass());
	TestEqual(TEXT("Normal end is distinguished"), Observer->PlaybackReasons[0], ENarrativeEndReason::Completed);
	TestFalse(TEXT("Completed once-only rejection"), Component->BeginDialogue(UNarrativeRuntimeOnceDialogue::StaticClass()));
	TestEqual(TEXT("Completion refusal emits no start"), Observer->PlaybackStarts.Num(), 1);
	Observer->OnPlaybackStarted = nullptr; Observer->OnPlaybackEnded = nullptr;
	Component->BeginDialogue(UNarrativeRuntimeReplayableDialogue::StaticClass());
	Component->StopDialogue(); Component->StopDialogue();
	TestEqual(TEXT("Manual cancellation is distinguished"), Observer->PlaybackReasons.Last(), ENarrativeEndReason::Cancelled);
	TestTrue(TEXT("Replay attempts have different identities"), Observer->PlaybackStarts.Last().PlaybackId != First.PlaybackId);
	TestEqual(TEXT("Repeated stop emits no duplicate"), Observer->PlaybackEnds.Num(), 2);
	Component->BeginDialogue(UNarrativeRuntimeReplayableDialogue::StaticClass());
	R.Progress->ResetAllDialogueCompletions();
	TestEqual(TEXT("Progress replacement cancels accepted playback"), Observer->PlaybackReasons.Last(), ENarrativeEndReason::Cancelled);
	auto* Variables = NewObject<UNarrativeSetVariablesNodeInfo>();
	FNarrativeVariableAssignment Assignment; Assignment.VariableName = TEXT("MissingLifecycleVariable");
	Assignment.Value.AddProperty(TEXT("Value"), EPropertyBagPropertyType::Int32);
	Variables->VariableAssignments.Add(Assignment);
	auto* Bad = R.F.Playback.Node(Variables);
	R.F.Playback.Link(R.F.Playback.Graph->EntryNode, Bad);
	Component->BeginDialogue(UNarrativeRuntimeReplayableDialogue::StaticClass());
	TestEqual(TEXT("Execution failure is distinguished"), Observer->PlaybackReasons.Last(), ENarrativeEndReason::Failed);
	TestFalse(TEXT("Failure has a diagnostic"), Observer->PlaybackDiagnostics.Last().IsEmpty());
	TestEqual(TEXT("All accepted requests have paired start/end"), Observer->PlaybackStarts.Num(), Observer->PlaybackEnds.Num());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDialogueSpeakerPresentationTest, "IronicRPG.Narrative.Runtime.SpeakerStagingAndStoryMode",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDialogueSpeakerPresentationTest::RunTest(const FString&)
{
	using namespace NarrativeRuntimeTests;
	FReplayFixture R;
	auto* Component = R.F.Playback.Component.Get();
	const FGuid PresentId = FGuid::NewGuid();
	const FGuid LateId = FGuid::NewGuid();
	auto* Present = R.F.World->SpawnActor<ACharacter>();
	Present->GetCharacterMovement()->SetMovementMode(MOVE_Flying);
	auto* Unstaged = R.F.World->SpawnActor<AActor>();

	FDialogueStartContext Context;
	Context.SpeakerActors.Add(PresentId, Present);
	Context.SpeakersStagedAtStart.Add(PresentId);
	FGuid PlaybackId;
	if (!TestTrue(TEXT("Dialogue can start without the late speaker"),
		Component->BeginDialogueWithContext(UNarrativeRuntimeReplayableDialogue::StaticClass(), Context, PlaybackId))) { return false; }
	// A native test class does not copy arbitrary runtime edits to its CDO.
	Component->GetActiveDialogue()->Speakers.AddDefaulted_GetRef().SpeakerGuid = PresentId;
	Component->GetActiveDialogue()->Speakers.AddDefaulted_GetRef().SpeakerGuid = LateId;
	TestTrue(TEXT("Only the explicitly staged speaker starts hidden"), Present->IsHidden() && !Unstaged->IsHidden());
	TestFalse(TEXT("The staged actor does not collide"), Present->GetActorEnableCollision());
	TestEqual(TEXT("A staged character cannot fall or follow"),
		Present->GetCharacterMovement()->MovementMode.GetValue(), MOVE_None);
	TestNull(TEXT("Missing speaker remains unbound"), Component->GetSpeakerActor(LateId));
	auto* Late = R.F.World->SpawnActor<APawn>();
	auto* AI = R.F.World->SpawnActor<ARPGAIController>();
	AI->Possess(Late);
	if (!TestEqual(TEXT("AI possesses the late actor"), AI->GetPawn().Get(), Late)) { return false; }
	TestFalse(TEXT("An old playback cannot bind a new actor"), Component->BindSpeakerActor(FGuid::NewGuid(), LateId, Late));
	TestTrue(TEXT("The current playback can bind the late actor"), Component->BindSpeakerActor(PlaybackId, LateId, Late));
	TestEqual(TEXT("Late actor becomes usable"), Component->GetSpeakerActor(LateId), static_cast<AActor*>(Late));
	TestTrue(TEXT("Explicit reveal releases the original staging"), Component->SetSpeakerStaged(PlaybackId, PresentId, false));
	TestTrue(TEXT("Reveal restores appearance and collision"), !Present->IsHidden() && Present->GetActorEnableCollision());
	TestEqual(TEXT("Reveal restores movement mode"), Present->GetCharacterMovement()->MovementMode.GetValue(), MOVE_Flying);

	const FGuid OtherOwner = FGuid::NewGuid();
	TestTrue(TEXT("Dialogue can request AI story mode"), Component->SetActorStoryMode(PlaybackId, Late, true));
	TestTrue(TEXT("AI exposes the fact to the StateTree"), AI->IsStoryModeRequested());
	TestTrue(TEXT("Another story request can coexist"), AI->SetStoryModeRequest(OtherOwner, true));
	TestTrue(TEXT("An explicit stage can be acquired again"), Component->SetSpeakerStaged(PlaybackId, PresentId, true));
	Component->StopDialogue();
	TestTrue(TEXT("Cancellation restores the staged actor"), !Present->IsHidden() && Present->GetActorEnableCollision());
	TestNull(TEXT("Cancellation clears the late binding"), Component->GetSpeakerActor(LateId));
	TestFalse(TEXT("The finished playback cannot release the other request"), AI->SetStoryModeRequest(PlaybackId, false));
	TestTrue(TEXT("Another source still owns a story request"), AI->IsStoryModeRequested());
	TestTrue(TEXT("The owner can release its own request"), AI->SetStoryModeRequest(OtherOwner, false));
	TestFalse(TEXT("The last release clears the StateTree fact"), AI->IsStoryModeRequested());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDialogueAutomaticStoryModeTest, "IronicRPG.Narrative.Runtime.AutomaticSpeakerStoryMode",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDialogueAutomaticStoryModeTest::RunTest(const FString&)
{
	using namespace NarrativeRuntimeTests;
	FReplayFixture R;
	auto* Component = R.F.Playback.Component.Get();
	auto* Observer = R.F.Playback.Observer.Get();
	auto* World = R.F.World;
	auto* Pawn = World->SpawnActor<APawn>();
	auto* AI = World->SpawnActor<ARPGAIController>();
	AI->Possess(Pawn);
	TArray<bool> Events;
	Observer->OnStoryModeChanged = [&](bool bRequested) { Events.Add(bRequested); };
	ON_SCOPE_EXIT { Observer->OnStoryModeChanged = nullptr; };
	AI->OnStoryModeRequestedChanged.AddDynamic(Observer, &UNarrativeRuntimeObserver::StoryModeChanged);
	const FGuid First = FGuid::NewGuid(), Second = FGuid::NewGuid();
	FDialogueStartContext Context;
	Context.SpeakerActors.Add(First, Pawn);
	Context.SpeakerActors.Add(Second, Pawn);
	FGuid PlaybackId;
	if (!TestTrue(TEXT("Initial speaker bindings start dialogue"),
		Component->BeginDialogueWithContext(UNarrativeRuntimeReplayableDialogue::StaticClass(), Context, PlaybackId))) { return false; }
	Component->GetActiveDialogue()->Speakers.AddDefaulted_GetRef().SpeakerGuid = First;
	Component->GetActiveDialogue()->Speakers.AddDefaulted_GetRef().SpeakerGuid = Second;
	TestTrue(TEXT("Joining dialogue automatically requests AI story mode"), AI->IsStoryModeRequested());
	TestTrue(TEXT("Duplicate roles produce only one enter notification"), Events.Num() == 1 && Events[0]);
	Component->BindSpeakerActor(PlaybackId, First, nullptr);
	TestTrue(TEXT("Another role keeps the same actor in story mode"), AI->IsStoryModeRequested() && Events.Num() == 1);
	TestTrue(TEXT("Explicit requests can coexist with automatic participation"), Component->SetActorStoryMode(PlaybackId, Pawn, true));
	Component->SetActorStoryMode(PlaybackId, Pawn, false);
	TestTrue(TEXT("Releasing an explicit request preserves automatic participation"), AI->IsStoryModeRequested() && Events.Num() == 1);
	Component->BindSpeakerActor(PlaybackId, Second, nullptr);
	TestTrue(TEXT("The last role leaving sends one exit notification"), !AI->IsStoryModeRequested() && Events.Num() == 2 && !Events[1]);
	Component->BindSpeakerActor(PlaybackId, First, Pawn);
	TestTrue(TEXT("A late binding automatically requests story mode"), AI->IsStoryModeRequested());
	auto* Replacement = World->SpawnActor<APawn>();
	auto* NextAI = World->SpawnActor<ARPGAIController>();
	NextAI->Possess(Replacement);
	Component->BindSpeakerActor(PlaybackId, First, Replacement);
	TestFalse(TEXT("Replacing a speaker releases the old actor"), AI->IsStoryModeRequested());
	TestTrue(TEXT("Replacing a speaker requests the new actor"), NextAI->IsStoryModeRequested());
	NextAI->UnPossess();
	TestFalse(TEXT("Losing AI control releases its request"), NextAI->IsStoryModeRequested());
	auto* NewAI = World->SpawnActor<ARPGAIController>();
	NewAI->Possess(Replacement);
	TestTrue(TEXT("Completed possession transfers the automatic request to the new AI"), NewAI->IsStoryModeRequested());
	auto* Player = World->SpawnActor<APlayerController>();
	Player->Possess(Replacement);
	TestFalse(TEXT("Player takeover releases AI story control"), NewAI->IsStoryModeRequested());
	NewAI->Possess(Replacement);
	TestTrue(TEXT("Returning the speaker to AI reacquires story mode"), NewAI->IsStoryModeRequested());
	const FGuid External = FGuid::NewGuid();
	NewAI->SetStoryModeRequest(External, true);
	Component->AdvanceDialogue();
	TestFalse(TEXT("Normal completion ends dialogue"), Component->IsDialogueActive());
	TestTrue(TEXT("Completion preserves another story owner"), NewAI->IsStoryModeRequested());
	NewAI->SetStoryModeRequest(External, false);
	TestFalse(TEXT("No dialogue request survives normal completion"), NewAI->IsStoryModeRequested());
	Component->BeginDialogueWithContext(UNarrativeRuntimeReplayableDialogue::StaticClass(), Context, PlaybackId);
	TestTrue(TEXT("Replay acquires a fresh automatic request"), AI->IsStoryModeRequested());
	TStrongObjectPtr<UNarrativeSystemComponent> OtherComponent(NewObject<UNarrativeSystemComponent>(R.F.Controller));
	R.F.Controller->AddInstanceComponent(OtherComponent.Get());
	OtherComponent->RegisterComponent();
	TestTrue(TEXT("Another playback can share the same AI speaker"),
		OtherComponent->BeginDialogueWithContext(UNarrativeRuntimeReplayableDialogue::StaticClass(), Context));
	Component->StopDialogue();
	TestTrue(TEXT("Cancellation preserves another playback's automatic request"), AI->IsStoryModeRequested());
	OtherComponent->StopDialogue();
	TestFalse(TEXT("The last playback releases automatic participation"), AI->IsStoryModeRequested());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDialogueStoryModeInteractionTest, "IronicRPG.Narrative.Runtime.StoryModeInteractionPhases",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDialogueStoryModeInteractionTest::RunTest(const FString&)
{
	FReplayFixture R;
	auto& F = R.F.Playback;
	auto* Component = F.Component.Get();
	auto* World = R.F.World;
	auto* Speaker = World->SpawnActor<APawn>();
	auto* SpeakerAI = World->SpawnActor<ARPGAIController>();
	SpeakerAI->Possess(Speaker);
	auto* Extra = World->SpawnActor<APawn>();
	auto* ExtraAI = World->SpawnActor<ARPGAIController>();
	ExtraAI->Possess(Extra);
	const FGuid SpeakerGuid = FGuid::NewGuid();
	FDialogueStartContext Context;
	Context.SpeakerActors.Add(SpeakerGuid, Speaker);
	Context.AdditionalParticipants.Add(Extra);
	auto* Intro = F.Line(TEXT("Before combat"));
	auto* FreeInfo = NewObject<UNarrativeInteractionModeNodeInfo>();
	FreeInfo->InteractionMode = EDialogueInteractionMode::FreeMovement;
	auto* Free = F.Node(FreeInfo);
	auto* CombatLine = F.Line(TEXT("Dialogue continues during combat"));
	auto* OptionsInfo = NewObject<UNarrativePlayerOptionsNodeInfo>();
	OptionsInfo->Options.AddDefaulted_GetRef().OptionGuid = FGuid::NewGuid();
	auto* Options = F.Node(OptionsInfo);
	auto* FocusInfo = NewObject<UNarrativeInteractionModeNodeInfo>();
	FocusInfo->InteractionMode = EDialogueInteractionMode::Focused;
	auto* Focus = F.Node(FocusInfo);
	auto* Outro = F.Line(TEXT("Focused again"));
	F.Link(F.Graph->EntryNode, Intro);
	F.Link(Intro, Free);
	F.Link(Free, CombatLine);
	F.Link(CombatLine, Options);
	F.Link(Options, Focus);
	F.Link(Focus, Outro);
	FGuid PlaybackId;
	if (!TestTrue(TEXT("Focused dialogue starts with participants"),
		Component->BeginDialogueWithContext(UNarrativeRuntimeReplayableDialogue::StaticClass(), Context, PlaybackId))) { return false; }
	Component->GetActiveDialogue()->Speakers.AddDefaulted_GetRef().SpeakerGuid = SpeakerGuid;
	TestTrue(TEXT("Focused controls both speakers and additional participants"), SpeakerAI->IsStoryModeRequested() && ExtraAI->IsStoryModeRequested());
	Component->AdvanceDialogue();
	TestEqual(TEXT("Graph enters FreeMovement and continues presenting lines"), Component->GetInteractionMode(), EDialogueInteractionMode::FreeMovement);
	TestTrue(TEXT("The same playback stays active during gameplay"), Component->IsDialogueActive() && Component->GetActivePlaybackId() == PlaybackId);
	TestFalse(TEXT("FreeMovement releases automatic speaker story mode before dialogue ends"), SpeakerAI->IsStoryModeRequested());
	TestFalse(TEXT("FreeMovement also releases additional participants"), ExtraAI->IsStoryModeRequested());
	TestEqual(TEXT("Speaker binding remains available to later nodes"), Component->GetSpeakerActor(SpeakerGuid), static_cast<AActor*>(Speaker));
	TestTrue(TEXT("Explicit story control still works during gameplay"), Component->SetActorStoryMode(PlaybackId, Speaker, true));
	Component->SetActorStoryMode(PlaybackId, Speaker, false);
	TestFalse(TEXT("Removing a manual source does not reacquire automatic control in FreeMovement"), SpeakerAI->IsStoryModeRequested());
	auto* Late = World->SpawnActor<APawn>();
	auto* LateAI = World->SpawnActor<ARPGAIController>();
	const FGuid LateHandle = Component->AddDialogueParticipant(PlaybackId, Late);
	LateAI->Possess(Late);
	TestTrue(TEXT("Participants may join during FreeMovement"), LateHandle.IsValid());
	TestFalse(TEXT("Late AI possession in FreeMovement does not freeze gameplay"), LateAI->IsStoryModeRequested());
	Component->AdvanceDialogue();
	TestEqual(TEXT("Options temporarily focus the UI"), Component->GetInteractionMode(), EDialogueInteractionMode::Focused);
	TestFalse(TEXT("Temporary option focus does not reacquire AI story mode"), SpeakerAI->IsStoryModeRequested());
	TestFalse(TEXT("Temporary option focus leaves extra actors autonomous"), ExtraAI->IsStoryModeRequested() || LateAI->IsStoryModeRequested());
	TestTrue(TEXT("A participant can leave while gameplay continues"), Component->RemoveDialogueParticipant(PlaybackId, LateHandle));
	Component->SelectOption(OptionsInfo->Options[0].OptionGuid);
	TestTrue(TEXT("Explicit Focused phase reacquires registered actors"), SpeakerAI->IsStoryModeRequested() && ExtraAI->IsStoryModeRequested());
	TestFalse(TEXT("A removed participant is not reacquired"), LateAI->IsStoryModeRequested());
	const FGuid OtherOwner = FGuid::NewGuid();
	ExtraAI->SetStoryModeRequest(OtherOwner, true);
	Component->SetInteractionMode(EDialogueInteractionMode::FreeMovement);
	TestFalse(TEXT("A second gameplay phase releases the speaker again"), SpeakerAI->IsStoryModeRequested());
	TestTrue(TEXT("Another system's story request survives the phase change"), ExtraAI->IsStoryModeRequested());
	ExtraAI->SetStoryModeRequest(OtherOwner, false);
	TestFalse(TEXT("The automatic extra request was released independently"), ExtraAI->IsStoryModeRequested());
	Component->AdvanceDialogue();
	TestFalse(TEXT("Remaining dialogue finishes normally in gameplay mode"), Component->IsDialogueActive());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDialogueFreeMovementStoryModeTest, "IronicRPG.Narrative.Runtime.FreeMovementParticipantLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDialogueFreeMovementStoryModeTest::RunTest(const FString&)
{
	FReplayFixture R;
	auto* Component = R.F.Playback.Component.Get();
	auto* Pawn = R.F.World->SpawnActor<APawn>();
	auto* AI = R.F.World->SpawnActor<ARPGAIController>();
	AI->Possess(Pawn);
	TGuardValue<EDialogueInteractionMode> DefaultMode(
		GetMutableDefault<UNarrativeRuntimeReplayableDialogue>()->DefaultInteractionMode, EDialogueInteractionMode::FreeMovement);
	FDialogueStartContext Context;
	const FGuid SpeakerGuid = FGuid::NewGuid();
	Context.SpeakerActors.Add(SpeakerGuid, Pawn);
	Context.AdditionalParticipants.Add(Pawn);
	if (!TestTrue(TEXT("Dialogue can begin directly in gameplay mode"),
		Component->BeginDialogueWithContext(UNarrativeRuntimeReplayableDialogue::StaticClass(), Context))) { return false; }
	TestFalse(TEXT("FreeMovement startup never automatically requests story mode"), AI->IsStoryModeRequested());
	Component->SetInteractionMode(EDialogueInteractionMode::Focused);
	TestTrue(TEXT("A later focused phase uses retained registration"), AI->IsStoryModeRequested());
	R.F.Playback.Observer->OnStoryModeChanged = [Component](bool bRequested) { if (!bRequested) { Component->StopDialogue(); } };
	AI->OnStoryModeRequestedChanged.AddDynamic(R.F.Playback.Observer.Get(), &UNarrativeRuntimeObserver::StoryModeChanged);
	Component->SetInteractionMode(EDialogueInteractionMode::FreeMovement);
	TestFalse(TEXT("Synchronous cancellation during phase release is safe"), Component->IsDialogueActive());
	TestFalse(TEXT("Canceled phase transition leaves no automatic request"), AI->IsStoryModeRequested());
	R.F.Playback.Observer->OnStoryModeChanged = nullptr;
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDialogueSelectiveStoryModeTest, "IronicRPG.Narrative.Runtime.KeepStoryModeParticipants",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDialogueSelectiveStoryModeTest::RunTest(const FString&)
{
	FReplayFixture R;
	auto& F = R.F.Playback;
	auto* C = F.Component.Get();
	auto* World = R.F.World;
	auto Spawn = [World]()
	{
		auto* Pawn = World->SpawnActor<APawn>();
		auto* AI = World->SpawnActor<ARPGAIController>();
		AI->Possess(Pawn);
		return TPair<APawn*, ARPGAIController*>(Pawn, AI);
	};
	const auto [Enemy, EnemyAI] = Spawn();
	const auto [Guide, GuideAI] = Spawn();
	const auto [Extra, ExtraAI] = Spawn();
	const auto [Outside, OutsideAI] = Spawn();
	const FName Tag(TEXT("CinematicWitness"));
	Extra->Tags.Add(Tag);
	Outside->Tags.Add(Tag);
	const FGuid GuideId = FGuid::NewGuid();
	auto* Intro = F.Line(TEXT("Before gameplay"));
	auto* SpeakerMode = NewObject<UNarrativeInteractionModeNodeInfo>();
	SpeakerMode->InteractionMode = EDialogueInteractionMode::FreeMovement;
	SpeakerMode->KeepStoryModeParticipants.AddDefaulted_GetRef().SpeakerGuid = GuideId;
	auto* TagMode = NewObject<UNarrativeInteractionModeNodeInfo>();
	TagMode->InteractionMode = EDialogueInteractionMode::FreeMovement;
	auto& TagRule = TagMode->KeepStoryModeParticipants.AddDefaulted_GetRef();
	TagRule.Source = EDialogueStoryModeParticipantSource::ParticipantTag;
	TagRule.ParticipantTag = Tag;
	auto* EmptyMode = NewObject<UNarrativeInteractionModeNodeInfo>();
	EmptyMode->InteractionMode = EDialogueInteractionMode::FreeMovement;
	UNarrativeRuntimeNode* Previous = Intro;
	F.Link(F.Graph->EntryNode, Intro);
	for (auto* Mode : { SpeakerMode, TagMode, EmptyMode })
	{
		auto* Node = F.Node(Mode);
		auto* Line = F.Line(TEXT("Gameplay continues"));
		F.Link(Previous, Node);
		F.Link(Node, Line);
		Previous = Line;
	}
	FDialogueStartContext Context;
	Context.AdditionalParticipants = { Enemy, Extra };
	FGuid PlaybackId;
	if (!TestTrue(TEXT("Focused phase starts"), C->BeginDialogueWithContext(UNarrativeRuntimeReplayableDialogue::StaticClass(), Context, PlaybackId)))
	{
		return false;
	}
	C->GetActiveDialogue()->Speakers.AddDefaulted_GetRef().SpeakerGuid = GuideId;
	C->AdvanceDialogue();
	TestTrue(TEXT("FreeMovement dialogue remains active"), C->IsDialogueActive() && C->GetInteractionMode() == EDialogueInteractionMode::FreeMovement);
	TestFalse(TEXT("Unselected enemy resumes gameplay"), EnemyAI->IsStoryModeRequested());
	TestFalse(TEXT("Unselected extra resumes gameplay"), ExtraAI->IsStoryModeRequested());
	TestTrue(TEXT("An unbound selected Speaker may arrive later"), C->BindSpeakerActor(PlaybackId, GuideId, Guide));
	TestTrue(TEXT("Late-bound selected Speaker acquires story mode during FreeMovement"), GuideAI->IsStoryModeRequested());
	const auto [Replacement, ReplacementAI] = Spawn();
	C->BindSpeakerActor(PlaybackId, GuideId, Replacement);
	TestFalse(TEXT("Replacing the selected Speaker releases its old Pawn"), GuideAI->IsStoryModeRequested());
	TestTrue(TEXT("Selection follows Speaker identity to its replacement"), ReplacementAI->IsStoryModeRequested());
	C->AdvanceDialogue();
	TestFalse(TEXT("The next node replaces rather than accumulates keep lists"), ReplacementAI->IsStoryModeRequested());
	TestTrue(TEXT("Participant tags retain registered silent actors"), ExtraAI->IsStoryModeRequested());
	TestFalse(TEXT("Matching tags never enroll unrelated world actors"), OutsideAI->IsStoryModeRequested());
	const auto [Late, LateAI] = Spawn();
	Late->Tags.Add(Tag);
	const FGuid LateHandle = C->AddDialogueParticipant(PlaybackId, Late);
	TestTrue(TEXT("Matching actors added after the mode node inherit its policy"), LateHandle.IsValid() && LateAI->IsStoryModeRequested());
	LateAI->UnPossess();
	LateAI->Possess(Late);
	TestTrue(TEXT("Selected participants reacquire their request after AI handoff"), LateAI->IsStoryModeRequested());
	TestTrue(TEXT("Manual requests coexist with retained automatic requests"), C->SetActorStoryMode(PlaybackId, Extra, true));
	C->AdvanceDialogue();
	TestFalse(TEXT("An empty next keep list releases the late participant"), LateAI->IsStoryModeRequested());
	TestTrue(TEXT("Changing policy preserves the separate manual request"), ExtraAI->IsStoryModeRequested());
	C->SetActorStoryMode(PlaybackId, Extra, false);
	TestFalse(TEXT("Empty policy left no automatic request behind"), ExtraAI->IsStoryModeRequested());
	C->SetInteractionMode(EDialogueInteractionMode::Focused);
	TestTrue(TEXT("Focused still reacquires all registered participants"), EnemyAI->IsStoryModeRequested() && ExtraAI->IsStoryModeRequested());
	C->StopDialogue();
	TestFalse(TEXT("Cancellation cleans the selected role"), ReplacementAI->IsStoryModeRequested());
	TestFalse(TEXT("Cancellation cleans tag participants"), ExtraAI->IsStoryModeRequested() || LateAI->IsStoryModeRequested());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDialogueSelectiveStoryLifecycleTest, "IronicRPG.Narrative.Runtime.KeepStoryModeLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDialogueSelectiveStoryLifecycleTest::RunTest(const FString&)
{
	FReplayFixture R;
	auto& F = R.F.Playback;
	auto* C = F.Component.Get();
	TGuardValue<EDialogueInteractionMode> DefaultMode(
		GetMutableDefault<UNarrativeRuntimeReplayableDialogue>()->DefaultInteractionMode, EDialogueInteractionMode::FreeMovement);
	auto* Pawn = R.F.World->SpawnActor<APawn>();
	auto* AI = R.F.World->SpawnActor<ARPGAIController>();
	AI->Possess(Pawn);
	auto* Late = R.F.World->SpawnActor<APawn>();
	auto* LateAI = R.F.World->SpawnActor<ARPGAIController>();
	LateAI->Possess(Late);
	const FName Tag(TEXT("KeepDuringGameplay"));
	Pawn->Tags.Add(Tag);
	Late->Tags.Add(Tag);
	auto* Intro = F.Line(TEXT("Before policy"));
	auto* Info = NewObject<UNarrativeInteractionModeNodeInfo>();
	Info->InteractionMode = EDialogueInteractionMode::FreeMovement;
	auto& Rule = Info->KeepStoryModeParticipants.AddDefaulted_GetRef();
	Rule.Source = EDialogueStoryModeParticipantSource::ParticipantTag;
	Rule.ParticipantTag = Tag;
	auto* Mode = F.Node(Info);
	F.Link(F.Graph->EntryNode, Intro);
	F.Link(Intro, Mode);
	F.Link(Mode, F.Line(TEXT("Policy is active")));
	FDialogueStartContext Context;
	Context.AdditionalParticipants.Add(Pawn);
	if (!TestTrue(TEXT("Gameplay dialogue starts before the policy"),
		C->BeginDialogueWithContext(UNarrativeRuntimeReplayableDialogue::StaticClass(), Context))) { return false; }
	const FGuid Handle = C->AddDialogueParticipant(C->GetActivePlaybackId(), Late);
	C->AdvanceDialogue();
	TestTrue(TEXT("Policy retains both registration sources"), AI->IsStoryModeRequested() && LateAI->IsStoryModeRequested());
	C->RemoveDialogueParticipant(C->GetActivePlaybackId(), Handle);
	TestFalse(TEXT("Removing the last registration releases a selected participant"), LateAI->IsStoryModeRequested());
	Pawn->Destroy();
	TestFalse(TEXT("Destroying a retained Pawn releases story control immediately"), AI->IsStoryModeRequested());
	TestTrue(TEXT("Losing a retained actor does not end the dialogue"), C->IsDialogueActive());
	C->StopDialogue();
	Context.AdditionalParticipants = { Late };
	C->BeginDialogueWithContext(UNarrativeRuntimeReplayableDialogue::StaticClass(), Context);
	TestFalse(TEXT("The old keep policy does not leak into a new FreeMovement playback"), LateAI->IsStoryModeRequested());
	F.Observer->OnStoryModeChanged = [C](bool bRequested) { if (bRequested) { C->StopDialogue(); } };
	LateAI->OnStoryModeRequestedChanged.AddDynamic(F.Observer.Get(), &UNarrativeRuntimeObserver::StoryModeChanged);
	C->AdvanceDialogue();
	TestFalse(TEXT("A retention notification can synchronously cancel playback"), C->IsDialogueActive());
	TestFalse(TEXT("Synchronous cancellation releases the just-acquired selected request"), LateAI->IsStoryModeRequested());
	F.Observer->OnStoryModeChanged = nullptr;
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDialogueParticipantGroupTest, "IronicRPG.Narrative.Runtime.ParticipantGroups",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDialogueParticipantGroupTest::RunTest(const FString&)
{
	FReplayFixture R;
	auto* Component = R.F.Playback.Component.Get();
	auto* PawnA = R.F.World->SpawnActor<APawn>();
	auto* PawnB = R.F.World->SpawnActor<APawn>();
	auto* A = R.F.World->SpawnActor<ARPGAIController>();
	auto* B = R.F.World->SpawnActor<ARPGAIController>();
	A->Possess(PawnA);
	B->Possess(PawnB);
	auto* Trigger = R.F.Trigger;
	Trigger->AdditionalParticipants = { PawnA, PawnB, PawnA, TSoftObjectPtr<AActor>() };
	const auto Context = Trigger->BuildStartContext(R.F.Controller, {});
	TestEqual(TEXT("Trigger snapshots unique loaded actors"), Context.AdditionalParticipants.Num(), 2);
	TestTrue(TEXT("Silent participants do not require speaker slots"), Context.SpeakerActors.IsEmpty());
	FGuid Playback;
	Trigger->DialogueClass = UNarrativeRuntimeReplayableDialogue::StaticClass();
	TestTrue(TEXT("Trigger starts dialogue with its group"), Trigger->TryStartDialogueWithSelection(R.F.Controller, FDialogueStartSelection(), Playback));
	TestTrue(TEXT("Separate instances of the same class each enter story mode"), A->IsStoryModeRequested() && B->IsStoryModeRequested());
	const FGuid External = FGuid::NewGuid();
	A->SetStoryModeRequest(External, true);
	Component->AdvanceDialogue();
	TestFalse(TEXT("Normal completion releases every group actor"), B->IsStoryModeRequested());
	TestTrue(TEXT("Normal completion preserves an external owner"), A->IsStoryModeRequested());
	A->SetStoryModeRequest(External, false);
	TestFalse(TEXT("Only the external owner remained"), A->IsStoryModeRequested());

	Component->BeginDialogue(UNarrativeRuntimeReplayableDialogue::StaticClass());
	Playback = Component->GetActivePlaybackId();
	const FGuid First = Component->AddDialogueParticipant(Playback, PawnA);
	const FGuid Second = Component->AddDialogueParticipant(Playback, PawnA);
	TestTrue(TEXT("Each source owns a valid distinct registration"), First.IsValid() && Second.IsValid() && First != Second);
	TestTrue(TEXT("A registration can be released"), Component->RemoveDialogueParticipant(Playback, First));
	TestTrue(TEXT("A second source preserves participation"), A->IsStoryModeRequested());
	const FGuid Speaker = FGuid::NewGuid();
	Component->GetActiveDialogue()->Speakers.AddDefaulted_GetRef().SpeakerGuid = Speaker;
	Component->BindSpeakerActor(Playback, Speaker, PawnA);
	Component->RemoveDialogueParticipant(Playback, Second);
	TestTrue(TEXT("A speaker preserves participation after the last group source leaves"), A->IsStoryModeRequested());
	const FGuid Third = Component->AddDialogueParticipant(Playback, PawnA);
	Component->BindSpeakerActor(Playback, Speaker, nullptr);
	TestTrue(TEXT("A group source preserves participation after the last speaker leaves"), A->IsStoryModeRequested());
	Component->RemoveDialogueParticipant(Playback, Third);
	TestFalse(TEXT("Removing the last source releases story mode"), A->IsStoryModeRequested());
	TestFalse(TEXT("A released handle is not reusable"), Component->RemoveDialogueParticipant(Playback, Third));
	TestFalse(TEXT("A stale playback cannot add participants"), Component->AddDialogueParticipant(FGuid::NewGuid(), PawnA).IsValid());
	TestFalse(TEXT("An empty actor cannot join"), Component->AddDialogueParticipant(Playback, nullptr).IsValid());
	{
		FOverlapFixture Other;
		TestFalse(TEXT("Actors from another World cannot join"), Component->AddDialogueParticipant(Playback, Other.Pawn).IsValid());
	}
	const FGuid Last = Component->AddDialogueParticipant(Playback, PawnB);
	TestFalse(TEXT("A different playback cannot release a handle"), Component->RemoveDialogueParticipant(FGuid::NewGuid(), Last));
	Component->StopDialogue();
	TestFalse(TEXT("Cancellation releases remaining group requests"), A->IsStoryModeRequested() || B->IsStoryModeRequested());
	Component->BeginDialogue(UNarrativeRuntimeReplayableDialogue::StaticClass());
	TestFalse(TEXT("Registrations do not leak into the next playback"), B->IsStoryModeRequested());
	TestFalse(TEXT("A handle from an earlier playback cannot release new participation"),
		Component->RemoveDialogueParticipant(Component->GetActivePlaybackId(), Last));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDialogueParticipantLifecycleTest, "IronicRPG.Narrative.Runtime.ParticipantLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDialogueParticipantLifecycleTest::RunTest(const FString&)
{
	FReplayFixture R;
	auto* Component = R.F.Playback.Component.Get();
	auto* Observer = R.F.Playback.Observer.Get();
	auto* Pawn = R.F.World->SpawnActor<APawn>();
	auto* AI = R.F.World->SpawnActor<ARPGAIController>();
	Component->BeginDialogue(UNarrativeRuntimeReplayableDialogue::StaticClass());
	const FGuid Playback = Component->GetActivePlaybackId();
	const FGuid Handle = Component->AddDialogueParticipant(Playback, Pawn);
	TestTrue(TEXT("An unpossessed actor can join before its AI exists"), Handle.IsValid());
	AI->Possess(Pawn);
	TestTrue(TEXT("Late completed possession acquires story mode"), AI->IsStoryModeRequested());
	auto* NextAI = R.F.World->SpawnActor<ARPGAIController>();
	NextAI->Possess(Pawn);
	TestFalse(TEXT("The former controller releases its request"), AI->IsStoryModeRequested());
	TestTrue(TEXT("The new controller inherits participation"), NextAI->IsStoryModeRequested());
	auto* Player = R.F.World->SpawnActor<APlayerController>();
	Player->Possess(Pawn);
	TestFalse(TEXT("Player takeover releases AI control"), NextAI->IsStoryModeRequested());
	AI->Possess(Pawn);
	TestTrue(TEXT("AI takeover reacquires participation"), AI->IsStoryModeRequested());
	R.F.World->InitializeActorsForPlay(FURL());
	Pawn->DispatchBeginPlay();
	Pawn->Destroy();
	TestFalse(TEXT("Destroyed participants release story mode"), AI->IsStoryModeRequested());
	TestFalse(TEXT("Actor EndPlay invalidates all source registrations"), Component->RemoveDialogueParticipant(Playback, Handle));
	auto* Prop = R.F.World->SpawnActor<AActor>();
	const FGuid PropHandle = Component->AddDialogueParticipant(Playback, Prop);
	TestTrue(TEXT("Non-Pawn participants may join without AI"), PropHandle.IsValid());
	Prop->Destroy();
	TestFalse(TEXT("Non-Pawn EndPlay also removes its registration"), Component->RemoveDialogueParticipant(Playback, PropHandle));

	auto* Late = R.F.World->SpawnActor<APawn>();
	auto* LateAI = R.F.World->SpawnActor<ARPGAIController>();
	LateAI->Possess(Late);
	LateAI->OnStoryModeRequestedChanged.AddDynamic(Observer, &UNarrativeRuntimeObserver::StoryModeChanged);
	ON_SCOPE_EXIT { Observer->OnStoryModeChanged = nullptr; };
	Observer->OnStoryModeChanged = [Component](bool bRequested) { if (bRequested) { Component->StopDialogue(); } };
	TestFalse(TEXT("Synchronous cancellation returns no live participant handle"), Component->AddDialogueParticipant(Playback, Late).IsValid());
	TestFalse(TEXT("Synchronous cancellation releases the newly installed request"), LateAI->IsStoryModeRequested());
	Observer->OnStoryModeChanged = nullptr;
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDialogueParticipantTerminationTest, "IronicRPG.Narrative.Runtime.ParticipantTermination",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDialogueParticipantTerminationTest::RunTest(const FString&)
{
	for (const bool bEndPlay : { false, true })
	{
		FReplayFixture R;
		auto* Component = R.F.Playback.Component.Get();
		if (!bEndPlay)
		{
			auto* Info = NewObject<UNarrativeBranchNodeInfo>();
			Info->ImplementationType = EConditionImplementationType::CIT_ConditionFunction;
			Info->CallableBindingName = TEXT("MissingParticipantPredicate");
			auto* Current = R.F.Playback.Graph->EntryNode->OutputPins[0]->Connection->Parent;
			R.F.Playback.Link(Current, R.F.Playback.Node(Info, 2));
		}
		auto* Pawn = R.F.World->SpawnActor<APawn>();
		auto* AI = R.F.World->SpawnActor<ARPGAIController>();
		AI->Possess(Pawn);
		FDialogueStartContext Context;
		Context.AdditionalParticipants.Add(Pawn);
		TestTrue(TEXT("Termination fixture starts"), Component->BeginDialogueWithContext(UNarrativeRuntimeReplayableDialogue::StaticClass(), Context));
		TestTrue(TEXT("The participant initially owns story mode"), AI->IsStoryModeRequested());
		if (bEndPlay)
		{
			Component->DestroyComponent();
			TestEqual(TEXT("Component EndPlay reports cancellation"), R.F.Playback.Observer->LastReason, ENarrativeEndReason::Cancelled);
		}
		else
		{
			Component->AdvanceDialogue();
			TestEqual(TEXT("Graph failure reports failure"), R.F.Playback.Observer->LastReason, ENarrativeEndReason::Failed);
		}
		TestFalse(TEXT("Failure and EndPlay release all participant requests"), AI->IsStoryModeRequested());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDialogueAutomaticStoryReentryTest, "IronicRPG.Narrative.Runtime.AutomaticStoryModeReentry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDialogueAutomaticStoryReentryTest::RunTest(const FString&)
{
	using namespace NarrativeRuntimeTests;
	FReplayFixture R;
	auto* Component = R.F.Playback.Component.Get();
	auto* Observer = R.F.Playback.Observer.Get();
	auto* Pawn = R.F.World->SpawnActor<APawn>();
	auto* OtherPawn = R.F.World->SpawnActor<APawn>();
	auto* AI = R.F.World->SpawnActor<ARPGAIController>();
	auto* OtherAI = R.F.World->SpawnActor<ARPGAIController>();
	AI->Possess(Pawn);
	OtherAI->Possess(OtherPawn);
	AI->OnStoryModeRequestedChanged.AddDynamic(Observer, &UNarrativeRuntimeObserver::StoryModeChanged);
	ON_SCOPE_EXIT { Observer->OnStoryModeChanged = nullptr; };
	const FGuid First = FGuid::NewGuid(), Second = FGuid::NewGuid();
	Component->BeginDialogue(UNarrativeRuntimeReplayableDialogue::StaticClass());
	const FGuid PlaybackId = Component->GetActivePlaybackId();
	Component->GetActiveDialogue()->Speakers.AddDefaulted_GetRef().SpeakerGuid = First;
	Component->GetActiveDialogue()->Speakers.AddDefaulted_GetRef().SpeakerGuid = Second;
	Observer->OnStoryModeChanged = [=](bool bRequested)
	{
		if (bRequested) { Component->BindSpeakerActor(PlaybackId, Second, OtherPawn); }
	};
	TestTrue(TEXT("An enter callback can add another speaker"), Component->BindSpeakerActor(PlaybackId, First, Pawn));
	TestTrue(TEXT("Both reentrant bindings own story requests"), AI->IsStoryModeRequested() && OtherAI->IsStoryModeRequested());
	Component->BindSpeakerActor(PlaybackId, First, nullptr);
	Observer->OnStoryModeChanged = [Component](bool bRequested) { if (bRequested) { Component->StopDialogue(); } };
	TestFalse(TEXT("An enter callback may cancel the binding's playback"), Component->BindSpeakerActor(PlaybackId, First, Pawn));
	TestFalse(TEXT("Reentrant cancellation leaves no active playback"), Component->IsDialogueActive());
	TestFalse(TEXT("Reentrant cancellation releases every automatic request"), AI->IsStoryModeRequested() || OtherAI->IsStoryModeRequested());
	Observer->OnStoryModeChanged = nullptr;
	Component->BeginDialogue(UNarrativeRuntimeReplayableDialogue::StaticClass());
	Component->GetActiveDialogue()->Speakers.AddDefaulted_GetRef().SpeakerGuid = First;
	Component->BindSpeakerActor(Component->GetActivePlaybackId(), First, Pawn);
	R.F.World->InitializeActorsForPlay(FURL());
	Pawn->DispatchBeginPlay();
	Pawn->Destroy();
	TestFalse(TEXT("Actor EndPlay releases its story request"), AI->IsStoryModeRequested());
	TestNull(TEXT("Ended actors are removed from speaker bindings"), Component->GetSpeakerActor(First));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDialogueEndReadyTest, "IronicRPG.Narrative.Subsystem.EndNotificationAllowsNextPlayback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDialogueEndReadyTest::RunTest(const FString&)
{
	using namespace NarrativeRuntimeTests;
	FReplayFixture R;
	auto* Observer = R.F.Playback.Observer.Get();
	auto* Component = R.F.Playback.Component.Get();
	auto DialogueClass = UNarrativeRuntimeReplayableDialogue::StaticClass();
	R.Progress->OnDialogueEnded.AddDynamic(Observer, &UNarrativeRuntimeObserver::PlaybackEnded);

	bool bStartedFromSubsystem = false;
	Observer->OnPlaybackEnded = [&](const FDialoguePlaybackInfo&, ENarrativeEndReason Reason)
	{
		if (Reason == ENarrativeEndReason::Completed) { bStartedFromSubsystem = Component->BeginDialogue(DialogueClass); }
	};
	TestTrue(TEXT("First dialogue starts"), Component->BeginDialogue(DialogueClass));
	const FGuid First = Component->GetActivePlaybackId();
	TestTrue(TEXT("Finish the first dialogue"), Component->AdvanceDialogue());
	TestTrue(TEXT("Subsystem end callback can start a dialogue"), bStartedFromSubsystem);
	TestTrue(TEXT("New dialogue survives the old playback stack"), Component->GetActivePlaybackId().IsValid() &&
		Component->GetActivePlaybackId() != First && Component->IsDialogueActive());
	Observer->OnPlaybackEnded = nullptr;
	Component->StopDialogue();

	bool bStartedFromComponent = false;
	Observer->OnEnded = [&]()
	{
		bStartedFromComponent = Component->BeginDialogue(DialogueClass);
	};
	TestTrue(TEXT("Start another dialogue"), Component->BeginDialogue(DialogueClass));
	Component->StopDialogue();
	TestTrue(TEXT("Component end callback can start a dialogue"), bStartedFromComponent);
	TestTrue(TEXT("Next dialogue still plays after StopDialogue returns"), Component->IsDialogueActive());
	Observer->OnEnded = nullptr;
	Component->StopDialogue();

	// Two instant runs can finish on the same call stack without interleaving their end broadcasts.
	R.F.Playback.Graph->EntryNode->OutputPins[0]->Connection = nullptr;
	TArray<FString> EndOrder;
	bool bRestartedInstantly = false;
	Observer->OnPlaybackEnded = [&](const FDialoguePlaybackInfo&, ENarrativeEndReason)
	{
		EndOrder.Add(TEXT("Subsystem"));
		if (EndOrder.Num() == 1) { bRestartedInstantly = Component->BeginDialogue(DialogueClass); }
	};
	Observer->OnEnded = [&]() { EndOrder.Add(TEXT("Component")); };
	TestTrue(TEXT("Instant dialogue is accepted"), Component->BeginDialogue(DialogueClass));
	TestTrue(TEXT("Instant completion can chain another playback"), bRestartedInstantly);
	TestEqual(TEXT("End notification pairs stay ordered"), FString::Join(EndOrder, TEXT(", ")),
		FString(TEXT("Subsystem, Component, Subsystem, Component")));
	Observer->OnPlaybackEnded = nullptr;
	Observer->OnEnded = nullptr;
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDialogueSubsystemReentrantLifecycleTest, "IronicRPG.Narrative.Subsystem.LifecycleReentrancyAndOwnerEnd",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDialogueSubsystemReentrantLifecycleTest::RunTest(const FString&)
{
	using namespace NarrativeRuntimeTests;
	FReplayFixture R;
	auto* Observer = R.F.Playback.Observer.Get();
	auto* Component = R.F.Playback.Component.Get();
	R.Progress->OnDialogueStarted.AddDynamic(Observer, &UNarrativeRuntimeObserver::PlaybackStarted);
	R.Progress->OnDialogueEnded.AddDynamic(Observer, &UNarrativeRuntimeObserver::PlaybackEnded);
	Observer->OnPlaybackStarted = [&](const FDialoguePlaybackInfo& Info)
	{
		const FGuid Id = Info.PlaybackId;
		Component->StopDialogue(); CollectGarbage(RF_NoFlags);
		TestEqual(TEXT("Start payload survives reentrant end and GC"), Info.PlaybackId, Id);
		TestEqual(TEXT("Start snapshot still names the original component"), Info.Component.Get(), Component);
	};
	TestTrue(TEXT("Accepted even when observer immediately cancels"), Component->BeginDialogue(UNarrativeRuntimeReplayableDialogue::StaticClass()));
	TestEqual(TEXT("No graph presentation after start callback stops it"), Observer->LineCount, 0);
	TestEqual(TEXT("One start and one end"), Observer->PlaybackStarts.Num() + Observer->PlaybackEnds.Num(), 2);
	TestEqual(TEXT("Immediate cancellation pairs with the original identity"),
		Observer->PlaybackStarts[0].PlaybackId, Observer->PlaybackEnds[0].PlaybackId);
	Observer->OnPlaybackStarted = nullptr;
	Component->BeginDialogue(UNarrativeRuntimeReplayableDialogue::StaticClass());
	Component->DestroyComponent();
	TestEqual(TEXT("Owner end is cancellation"), Observer->PlaybackReasons.Last(), ENarrativeEndReason::Cancelled);
	Component->StopDialogue();
	TestEqual(TEXT("Owner end is only notified once"), Observer->PlaybackEnds.Num(), 2);
	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDialogueSubsystemConcurrentLifecycleTest, "IronicRPG.Narrative.Subsystem.LifecycleCallersAndGameInstances",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDialogueSubsystemConcurrentLifecycleTest::RunTest(const FString&)
{
	using namespace NarrativeRuntimeTests;
	FReplayFixture R;
	auto* Observer = R.F.Playback.Observer.Get();
	R.Progress->OnDialogueStarted.AddDynamic(Observer, &UNarrativeRuntimeObserver::PlaybackStarted);
	R.Progress->OnDialogueEnded.AddDynamic(Observer, &UNarrativeRuntimeObserver::PlaybackEnded);
	auto* OtherOwner = R.F.World->SpawnActor<APlayerController>();
	TStrongObjectPtr<UNarrativeSystemComponent> Other(NewObject<UNarrativeSystemComponent>(OtherOwner));
	OtherOwner->AddInstanceComponent(Other.Get()); Other->RegisterComponent();
	R.F.Playback.Component->BeginDialogue(UNarrativeRuntimeReplayableDialogue::StaticClass());
	Other->BeginDialogue(UNarrativeRuntimeReplayableDialogue::StaticClass());
	if (!TestEqual(TEXT("One subsystem observes both callers"), Observer->PlaybackStarts.Num(), 2)) { return false; }
	TestTrue(TEXT("Concurrent playbacks have distinct identities"), Observer->PlaybackStarts[0].PlaybackId != Observer->PlaybackStarts[1].PlaybackId);
	TestEqual(TEXT("Second caller remains identifiable"), Observer->PlaybackStarts[1].Component.Get(), Other.Get());
	R.F.Playback.Component->StopDialogue(); Other->AdvanceDialogue();
	if (!TestEqual(TEXT("Both callers settle"), Observer->PlaybackEnds.Num(), 2)) { return false; }
	for (int32 Index = 0; Index < 2; ++Index)
	{
		TestEqual(TEXT("Each ending identifies its original caller"),
			Observer->PlaybackEnds[Index].PlaybackId, Observer->PlaybackStarts[Index].PlaybackId);
	}
	{
		FReplayFixture Isolated;
		Isolated.F.Playback.Component->BeginDialogue(UNarrativeRuntimeReplayableDialogue::StaticClass());
		Isolated.F.Playback.Component->StopDialogue();
		TestEqual(TEXT("Another GameInstance does not leak starts"), Observer->PlaybackStarts.Num(), 2);
		TestEqual(TEXT("Another GameInstance does not leak ends"), Observer->PlaybackEnds.Num(), 2);
	}
	return true;
}

#endif
