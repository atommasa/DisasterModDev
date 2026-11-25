// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Tests/NarrativeRuntimeTestTypes.h"
#include "Tests/NarrativeQTETestTypes.h"
#include "Nodes/NarrativeQTENodeInfo.h"
#include "Nodes/NarrativeFadeNodeInfo.h"
#include "Nodes/NarrativeSetVariablesNodeInfo.h"
#include "Nodes/NarrativeSetCameraNodeInfo.h"
#include "Nodes/NarrativeInteractionModeNodeInfo.h"
#include "Transitions/ScreenTransitionSubsystem.h"
#include "Transitions/DialogueTransitionStyle.h"
#include "Camera/CameraActor.h"
#include "Nodes/NarrativeCutsceneNodeInfo.h"
#include "Narrative/Sequence/NarrativeSequenceMarks.h"
#include "LevelSequence.h"
#include "LevelSequenceActor.h"
#include "LevelSequencePlayer.h"
#include "MovieScene.h"
#include "EntitySystem/MovieSceneEntitySystemRunner.h"
#include "Nodes/NarrativeDialogueNodeInfo.h"
#include "Narrative/NarrativeQTEWidget.h"
#include "Characters/Components/CharacterAbilitySystemComponent.h"
#include "Components/UIControlComponent.h"
#include "Controllers/RPGPlayerController.h"
#include "EnhancedInputComponent.h"
#include "EnhancedPlayerInput.h"
#include "EnhancedInputSubsystems.h"
#include "InputMappingContext.h"
#include "InputAction.h"
#include "NativeGameplayTags.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/WorldSettings.h"
#include "GameFramework/PlayerState.h"
#include "Blueprint/WidgetTree.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopedCVar.h"
#include "Widgets/SOverlay.h"
#include "Widgets/SViewport.h"
#include "Slate/SceneViewport.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

namespace NarrativeQTETests
{
 UE_DEFINE_GAMEPLAY_TAG_STATIC(ExpectedTag, "Test.Narrative.QTE.Expected");
 UE_DEFINE_GAMEPLAY_TAG_STATIC(OtherTag, "Test.Narrative.QTE.Other");
	struct FFixture
	{
		TUniquePtr<FScopedCVar<int32>> CommonUICheck;
		TStrongObjectPtr<UGameInstance> Game{ NewObject<UGameInstance>(GEngine) };
		TStrongObjectPtr<UGameViewportClient> Viewport{ NewObject<UGameViewportClient>(GEngine) };
		TStrongObjectPtr<ULocalPlayer> Player{ NewObject<ULocalPlayer>(GEngine) };
		TStrongObjectPtr<UNarrativeRuntimeGraph> Graph{ NewObject<UNarrativeRuntimeGraph>() };
		TStrongObjectPtr<UNarrativeRuntimeGraph> Previous{ GetDefault<UNarrativeRuntimeTestDialogue>()->TestGraph };
		TStrongObjectPtr<UNarrativeRuntimeObserver> Observer{ NewObject<UNarrativeRuntimeObserver>() };
		TSharedPtr<SOverlay> Overlay;
		TSharedPtr<SViewport> ViewportWidget;
		TSharedPtr<FSceneViewport> SceneViewport;
		UWorld* World = nullptr;
		ARPGPlayerController* Controller = nullptr;
		UNarrativeSystemComponent* Component = nullptr;
		UUIControlComponent* UI = nullptr;
        URPGAbilitySystemComponent* ASC = nullptr;
        APawn* Pawn = nullptr;
        FGameplayTag Expected = ExpectedTag;
        FGameplayTag Other = OtherTag;
        TStrongObjectPtr<UNarrativeQTEObserver> QTEObserver{ NewObject<UNarrativeQTEObserver>() };

		FFixture()
		{
			if (IConsoleManager::Get().FindConsoleVariable(TEXT("CommonUI.Debug.CheckGameViewportClientValid")))
			{
				CommonUICheck = MakeUnique<FScopedCVar<int32>>(TEXT("CommonUI.Debug.CheckGameViewportClientValid"), 0);
			}
			Game->InitializeStandalone(FName(*FGuid::NewGuid().ToString()));
			World = Game->GetWorld();
			FWorldContext& Context = GEngine->GetWorldContextFromWorldChecked(World);
			Context.GameViewport = Viewport.Get();
			Viewport->Init(Context, Game.Get(), false);
			ViewportWidget = SNew(SViewport);
			Overlay = SNew(SOverlay);
			SceneViewport = FSceneViewport::Create(TStrongPtrVariant<FViewportClient>(Viewport.Get()), ViewportWidget);
			Viewport->SetViewportOverlayWidget(nullptr, Overlay.ToSharedRef());
			Game->AddLocalPlayer(Player.Get(), FPlatformUserId::CreateFromInternalId(0));
			Controller = World->SpawnActor<ARPGPlayerController>();
			Controller->Player = Player.Get();
			Player->PlayerController = Controller;
			Controller->PlayerInput = NewObject<UEnhancedPlayerInput>(Controller);
            Controller->InputComponent = NewObject<UEnhancedInputComponent>(Controller);
            Controller->InputComponent->RegisterComponent();
            Controller->SetControlMode(ERPGControlMode::Gameplay);
            UI = NewObject<UUIControlComponent>(Controller);
            Controller->AddInstanceComponent(UI);
            UI->RegisterComponent();
            FindFProperty<FClassProperty>(UI->GetClass(), TEXT("RootLayoutClass"))->SetObjectPropertyValue_InContainer(UI,
                UNarrativeQTETestRoot::StaticClass());
            auto* UIContext = NewObject<UInputMappingContext>(UI);
            FindFProperty<FObjectProperty>(UI->GetClass(), TEXT("InputMappingContext"))->SetObjectPropertyValue_InContainer(UI, UIContext);
            Pawn = World->SpawnActor<APawn>();
            Controller->Possess(Pawn);
            ASC = NewObject<URPGAbilitySystemComponent>(Pawn);
            Pawn->AddInstanceComponent(ASC);
            ASC->RegisterComponent();
            ASC->InitAbilityActorInfo(Pawn, Pawn);
            Component = NewObject<UNarrativeSystemComponent>(Controller);
			Controller->AddInstanceComponent(Component);
			Component->RegisterComponent();
			Observer->Component = Component;
			Component->OnLinePresented.AddDynamic(Observer.Get(), &UNarrativeRuntimeObserver::Line);
			Component->OnDialogueEnded.AddDynamic(Observer.Get(), &UNarrativeRuntimeObserver::Ended);
			GetMutableDefault<UNarrativeRuntimeTestDialogue>()->TestGraph = Graph.Get();
			Graph->EntryNode = Node(nullptr);
			Component->OnQTEPresented.AddDynamic(QTEObserver.Get(), &UNarrativeQTEObserver::Presented);
            Component->OnQTEEnded.AddDynamic(QTEObserver.Get(), &UNarrativeQTEObserver::Ended);
            auto& Settings = Component->QTEInputSettings;
            Settings.MappingContext = NewObject<UInputMappingContext>(Component);
            auto* RequiredAction = NewObject<UInputAction>(Component);
            auto* OtherAction = NewObject<UInputAction>(Component);
            RequiredAction->ValueType = OtherAction->ValueType = EInputActionValueType::Boolean;
            Settings.MappingContext->MapKey(RequiredAction, EKeys::SpaceBar);
            Settings.MappingContext->MapKey(OtherAction, EKeys::F);
            Settings.Bindings.Add({ Expected, RequiredAction });
            Settings.Bindings.Add({ Other, OtherAction });
			World->InitializeActorsForPlay(FURL());
			World->SetBegunPlay(true);
			Controller->DispatchBeginPlay();
		}

		~FFixture()
		{
			Component->StopDialogue();
			GetMutableDefault<UNarrativeRuntimeTestDialogue>()->TestGraph = Previous.Get();
			Controller->Destroy();
			World->SetBegunPlay(false);
			World->DestroyWorld(false);
			Player->PlayerController = nullptr;
			Game->RemoveLocalPlayer(Player.Get());
			SceneViewport->SetViewportClient(nullptr);
			SceneViewport.Reset();
			Game->Shutdown();
			GEngine->DestroyWorldContext(World);
		}

		UNarrativeRuntimeNode* Node(UNarrativeNodeInfo* Info)
		{
			auto* Result = NewObject<UNarrativeRuntimeNode>(Graph.Get());
			Result->NodeGuid = FGuid::NewGuid();
			Result->NodeInfo = Info;
			if (Info)
			{
				Info->Rename(nullptr, Result, REN_NonTransactional);
				Result->InputPin = NewObject<UNarrativeRuntimePin>(Result);
				Result->InputPin->Parent = Result;
			}
			auto* Output = NewObject<UNarrativeRuntimePin>(Result);
			Output->Parent = Result;
			Result->OutputPins.Add(Output);
			Graph->Nodes.Add(Result);
			return Result;
		}

        UNarrativeRuntimeNode* QTE(float Duration = 2.f, ENarrativeQTEWrongInputPolicy Wrong = ENarrativeQTEWrongInputPolicy::Ignore)
        {
            auto* Info = NewObject<UNarrativeQTENodeInfo>();
            Info->RequiredInputTag = Expected;
            Info->TimeLimit = Duration;
            Info->WrongInputPolicy = Wrong;
            auto* Result = Node(Info);
            Result->OutputPins[0]->PinName = TEXT("Success");
            auto* Failed = NewObject<UNarrativeRuntimePin>(Result);
            Failed->Parent = Result;
            Failed->PinName = TEXT("Failed");
            Result->OutputPins.Add(Failed);
            return Result;
        }
        UNarrativeRuntimeNode* Challenge(float Duration = 2.f, ENarrativeQTEWrongInputPolicy Wrong = ENarrativeQTEWrongInputPolicy::Ignore)
        {
            auto* Result = QTE(Duration, Wrong);
            Link(Graph->EntryNode, Result);
            Result->OutputPins[0]->Connection = Line(TEXT("success"))->InputPin;
            Result->OutputPins[1]->Connection = Line(TEXT("failed"))->InputPin;
            return Result;
        }
        bool Key(FKey Value, bool Down = true, bool Repeat = false)
        { return UI->RouteTaggedCaptureKey(UI->GetTopWidget(ERPGUILayer::Modal), Value, Down, Repeat); }

		UNarrativeRuntimeNode* Line(const TCHAR* Text)
		{
			auto* Info = NewObject<UNarrativeDialogueNodeInfo>();
			Info->DialogueLine.DialogueText = FText::FromString(Text);
			return Node(Info);
		}

		void Link(UNarrativeRuntimeNode* From, UNarrativeRuntimeNode* To) { From->OutputPins[0]->Connection = To->InputPin; }
		bool Begin() { return Component->BeginDialogue(UNarrativeRuntimeTestDialogue::StaticClass()); }
		void Tick(float Delta = 0.01f)
        {
            World->Tick(LEVELTICK_TimeOnly, Delta);
            FTSTicker::GetCoreTicker().Tick(Delta);
        }
	};
}
using namespace NarrativeQTETests;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeQTESuccessTest, "IronicRPG.Narrative.QTE.SuccessRoutingAndNativePage",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeQTESuccessTest::RunTest(const FString&)
{
 FFixture F;
 F.Challenge();
 int32 LowerCalls = 0;
 const auto Handle = F.ASC->RegisterInputTagListener(F.Observer.Get(), FInputTagListener::CreateLambda([&](const FGameplayTag&)
 { ++LowerCalls; return EInputRouteResult::PassThrough; }), 100);
 TestTrue(TEXT("Starts"), F.Begin());
 TestEqual(TEXT("Waiting"), F.Component->GetPlaybackState(), ENarrativePlaybackState::WaitingForQTE);
 TestFalse(TEXT("UI not ready on initial stack push"), F.Component->GetQTEView().bReady);
 TestFalse(TEXT("Advance cannot skip QTE"), F.Component->AdvanceDialogue());
 F.Tick();
 auto* Page = F.UI->GetTopWidget(ERPGUILayer::Modal);
 TestNotNull(TEXT("Native fallback"), Cast<UNarrativeQTEWidget>(Page));
 TestTrue(TEXT("Native fallback has real content"), Page && Page->WidgetTree && Page->WidgetTree->RootWidget);
 TestEqual(TEXT("Ready once"), F.QTEObserver->ReadyCount, 1);
 TestTrue(TEXT("Resolved actual input keys"), F.Component->GetQTEView().InputKeys.Contains(EKeys::SpaceBar));
 TestEqual(TEXT("Direct gameplay route cannot bypass captured input"), F.ASC->RouteInputTag(F.Expected), EInputRouteResult::Blocked);
 TestTrue(TEXT("Captured press consumed"), F.Key(EKeys::SpaceBar));
 TestEqual(TEXT("Input callback does not mutate graph synchronously"), F.Component->GetPlaybackState(), ENarrativePlaybackState::WaitingForQTE);
 F.Tick();
 TestEqual(TEXT("Success output"), F.Component->GetCurrentLine().DialogueText.ToString(), FString(TEXT("success")));
 TestEqual(TEXT("One result"), F.QTEObserver->EndCount, 1);
 TestEqual(TEXT("Success result"), F.QTEObserver->LastResult, ENarrativeQTEResult::Success);
 TestEqual(TEXT("Combo-priority listener did not receive QTE"), LowerCalls, 0);
 TestNull(TEXT("QTE page removed"), F.UI->GetTopWidget(ERPGUILayer::Modal));
 TestTrue(TEXT("Finishing key stays fenced until release"), F.UI->RouteTaggedCaptureKey(nullptr, EKeys::SpaceBar, true, true));
 TestTrue(TEXT("Final release consumed"), F.UI->RouteTaggedCaptureKey(nullptr, EKeys::SpaceBar, false));
 TestFalse(TEXT("New non-QTE press falls through"), F.UI->RouteTaggedCaptureKey(nullptr, EKeys::SpaceBar, true));
 const auto* Inputs = F.Player->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
 TestFalse(TEXT("Only QTE mapping released"), Inputs->HasMappingContext(F.Component->QTEInputSettings.MappingContext));
 F.Component->StopDialogue();
 TestEqual(TEXT("Previous control restored"), F.Controller->GetControlMode(), ERPGControlMode::Gameplay);
 F.ASC->RouteInputTag(F.Expected);
 TestEqual(TEXT("Unrelated listener retained"), LowerCalls, 1);
 F.ASC->UnregisterInputTagListener(Handle);
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeQTEFailureTest, "IronicRPG.Narrative.QTE.WrongInputAndTimeout",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeQTEFailureTest::RunTest(const FString&)
{
 for (int32 Case = 0; Case < 3; ++Case)
 {
  FFixture F;
  F.Challenge(0.2f, Case == 1 ? ENarrativeQTEWrongInputPolicy::Fail : ENarrativeQTEWrongInputPolicy::Ignore);
  TestTrue(TEXT("Starts"), F.Begin());
  F.Tick();
  if (Case < 2)
  {
   F.Key(EKeys::F); F.Tick();
   if (Case == 0)
   {
    TestEqual(TEXT("Ignored configured wrong key keeps waiting"), F.QTEObserver->EndCount, 0);
    F.Key(EKeys::SpaceBar); F.Tick();
   }
  }
  else { F.Tick(0.21f); F.Key(EKeys::SpaceBar); F.Tick(); }
  TestEqual(TEXT("One result"), F.QTEObserver->EndCount, 1);
  TestEqual(TEXT("Expected result"), F.QTEObserver->LastResult, Case == 0 ? ENarrativeQTEResult::Success :
   Case == 1 ? ENarrativeQTEResult::WrongInput : ENarrativeQTEResult::Timeout);
  TestEqual(TEXT("Expected graph output"), F.Component->GetCurrentLine().DialogueText.ToString(),
   FString(Case == 0 ? TEXT("success") : TEXT("failed")));
  F.Component->AdvanceDialogue();
  TestEqual(TEXT("Player failure still completes dialogue normally"), F.Observer->LastReason, ENarrativeEndReason::Completed);
 }
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeQTEFreshPressTest, "IronicRPG.Narrative.QTE.FreshPressAcrossRequestsAndModal",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeQTEFreshPressTest::RunTest(const FString&)
{
 FFixture F;
 auto* First = F.QTE(); auto* Second = F.QTE();
 F.Link(F.Graph->EntryNode, First); F.Link(First, Second); F.Link(Second, F.Line(TEXT("finished")));
 F.UI->RouteTaggedCaptureKey(nullptr, EKeys::SpaceBar, true);
 TestTrue(TEXT("Starts with held key"), F.Begin()); F.Tick();
 F.Key(EKeys::SpaceBar, true, true); F.Key(EKeys::SpaceBar); F.Tick();
 TestEqual(TEXT("Held and repeat do not pass first request"), F.QTEObserver->EndCount, 0);
 F.Key(EKeys::SpaceBar, false); F.Key(EKeys::SpaceBar); F.Tick(); F.Tick();
 const auto SecondID = F.Component->GetQTEView().RequestID;
 F.Key(EKeys::SpaceBar); F.Key(EKeys::SpaceBar, true, true); F.Tick();
 TestEqual(TEXT("Holding success key cannot pass next request"), F.QTEObserver->EndCount, 1);
 const float Remaining = F.Component->GetQTEView().RemainingTime;
 auto* Modal = F.UI->PushWidget(ERPGUILayer::System, UNarrativeRuntimeDefaultWidget::StaticClass(), FRPGUIOpenArgs(), true);
 F.Tick(0.1f); F.Tick(3.f);
 TestTrue(TEXT("Covered countdown suspended"), F.Component->GetQTEView().bSuspended);
 TestTrue(TEXT("Covered time not counted"), F.Component->GetQTEView().RemainingTime >= Remaining - 0.01f);
 F.UI->RouteTaggedCaptureKey(nullptr, EKeys::SpaceBar, false);
 F.UI->RouteTaggedCaptureKey(nullptr, EKeys::SpaceBar, true);
 F.UI->RemoveWidget(ERPGUILayer::System, Modal); F.Tick();
 F.Key(EKeys::SpaceBar); F.Tick();
 TestEqual(TEXT("Modal key cannot leak on resume"), F.Component->GetQTEView().RequestID, SecondID);
 F.Key(EKeys::SpaceBar, false); F.Key(EKeys::SpaceBar); F.Tick();
 TestEqual(TEXT("Fresh resumed press succeeds"), F.QTEObserver->EndCount, 2);
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeQTECancelTest, "IronicRPG.Narrative.QTE.CancellationAndIdentityLoss",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeQTECancelTest::RunTest(const FString&)
{
 for (int32 Case = 0; Case < 8; ++Case)
 {
  FFixture F; F.Challenge(); TestTrue(TEXT("Starts"), F.Begin()); F.Tick();
  F.Key(EKeys::SpaceBar);
  if (Case == 0) { F.Component->StopDialogue(); }
  if (Case == 1) { F.Controller->Possess(F.World->SpawnActor<APawn>()); }
  if (Case == 2) { F.ASC->InitAbilityActorInfo(F.Pawn, F.Pawn); }
  if (Case == 3) { F.UI->RemoveWidget(ERPGUILayer::Modal, F.UI->GetTopWidget(ERPGUILayer::Modal)); }
  if (Case == 4) { F.Component->DestroyComponent(); }
  if (Case == 5) { F.Controller->SetControlMode(ERPGControlMode::Gameplay); }
  if (Case == 6)
  {
   F.Pawn->RemoveOwnedComponent(F.ASC);
   auto* Replacement = NewObject<URPGAbilitySystemComponent>(F.Pawn);
   F.Pawn->AddInstanceComponent(Replacement); Replacement->RegisterComponent();
   Replacement->InitAbilityActorInfo(F.Pawn, F.Pawn);
  }
  if (Case == 7) { F.UI->GetRootLayout()->RemoveFromParent(); }
  F.Tick(); F.Tick();
  TestEqual(TEXT("Identity loss cancels rather than follows success"), F.QTEObserver->LastResult, ENarrativeQTEResult::Cancelled);
  TestEqual(TEXT("Result exactly once"), F.QTEObserver->EndCount, 1);
  TestEqual(TEXT("No branch line"), F.Observer->LineCount, 0);
  TestFalse(TEXT("No remaining input context"), F.Player->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>()->HasMappingContext(
   F.Component->QTEInputSettings.MappingContext));
 }
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeQTEConfigTest, "IronicRPG.Narrative.QTE.InvalidConfigurationAndDisabledBypass",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeQTEConfigTest::RunTest(const FString&)
{
 for (int32 Case = 0; Case < 4; ++Case)
 {
  FFixture F; auto* Node = F.Challenge();
  if (Case == 0) { F.Component->QTEInputSettings = {}; }
  if (Case == 1) { F.ASC->DestroyComponent(); }
  if (Case == 2) { CastChecked<UNarrativeQTENodeInfo>(Node->NodeInfo)->TimeLimit = 0; }
  if (Case == 3) { Node->NodeInfo->bEnabledInEditor = false; F.Component->QTEInputSettings = {}; }
  F.Begin();
  if (Case == 3) { TestEqual(TEXT("Disabled uses output zero without QTE configuration"), F.Observer->LineCount, 1); }
  else
  {
   TestEqual(TEXT("Configuration error fails whole dialogue"), F.Observer->LastReason, ENarrativeEndReason::Failed);
   TestEqual(TEXT("No branch for configuration errors"), F.Observer->LineCount, 0);
   TestFalse(TEXT("Diagnostic supplied"), F.Component->LastDiagnostic.IsEmpty());
  }
 }
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeQTEReentryTest, "IronicRPG.Narrative.QTE.ReadyAndResultReentry",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeQTEReentryTest::RunTest(const FString&)
{
 for (int32 Case = 0; Case < 2; ++Case)
 {
  FFixture F; F.Challenge();
  auto Cancel = [&] { F.Component->StopDialogue(); CollectGarbage(RF_NoFlags); };
  if (Case == 0) { F.QTEObserver->OnReady = Cancel; }
  else { F.QTEObserver->OnEnded = Cancel; }
  TestTrue(TEXT("Starts"), F.Begin()); F.Tick();
  if (Case == 1) { F.Key(EKeys::SpaceBar); F.Tick(); }
  TestEqual(TEXT("Reentry does not advance old graph"), F.Observer->LineCount, 0);
  TestEqual(TEXT("One dialogue cancellation"), F.Observer->EndCount, 1);
  TestNull(TEXT("Page removed"), F.UI->GetTopWidget(ERPGUILayer::Modal));
 }
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeQTEPauseTest, "IronicRPG.Narrative.QTE.PauseAndCaptureOwnership",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeQTEPauseTest::RunTest(const FString&)
{
 FFixture F; F.Challenge(); TestTrue(TEXT("Starts"), F.Begin()); F.Tick();
 auto* Page = F.UI->GetTopWidget(ERPGUILayer::Modal);
 FString Diagnostic;
 const auto Stolen = F.UI->AcquireTaggedInputCapture(F.Observer.Get(), Page, F.Component->QTEInputSettings,
  FOnCapturedInputTag::CreateLambda([](FGameplayTag) {}), Diagnostic);
 TestFalse(TEXT("Another owner cannot steal active capture"), Stolen.IsValid());
 F.UI->ReleaseTaggedInputCapture(FGuid::NewGuid());
 const float Before = F.Component->GetQTEView().RemainingTime;
 auto* Pauser = F.World->SpawnActor<APlayerState>();
 F.World->GetWorldSettings()->SetPauserPlayerState(Pauser);
 TestTrue(TEXT("Real world pause"), F.World->IsPaused()); F.Tick(3.f);
 TestFalse(TEXT("Paused input passes to other handlers"), F.Key(EKeys::SpaceBar));
 TestTrue(TEXT("Countdown stops when world paused"), F.Component->GetQTEView().RemainingTime >= Before - 0.01f);
 F.World->GetWorldSettings()->SetPauserPlayerState(nullptr); F.Tick();
 F.Key(EKeys::SpaceBar); F.Tick();
 TestEqual(TEXT("Held paused key cannot complete after resume"), F.QTEObserver->EndCount, 0);
 F.Key(EKeys::SpaceBar, false); F.Key(EKeys::SpaceBar); F.Tick();
 TestEqual(TEXT("Original lease still accepts fresh press"), F.QTEObserver->LastResult, ENarrativeQTEResult::Success);
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeQTEInputConfigTest, "IronicRPG.Narrative.QTE.InputProfileValidation",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeQTEInputConfigTest::RunTest(const FString&)
{
 FFixture F; FString Diagnostic;
 auto Settings = F.Component->QTEInputSettings;
 TestTrue(TEXT("Digital profile accepted"), Settings.Validate(Diagnostic));
 const FTaggedInputBinding Duplicate = Settings.Bindings[0];
 Settings.Bindings.Add(Duplicate);
 TestFalse(TEXT("Duplicate tags/actions rejected"), Settings.Validate(Diagnostic));
 Settings = F.Component->QTEInputSettings;
 Settings.Bindings[0].Action->ValueType = EInputActionValueType::Axis1D;
 TestFalse(TEXT("Analog actions unsupported in press-only QTE"), Settings.Validate(Diagnostic));
 Settings.Bindings[0].Action->ValueType = EInputActionValueType::Boolean;
 Settings.MappingContext->UnmapAll();
 Settings.MappingContext->MapKey(Settings.Bindings[0].Action, EKeys::MouseX);
 TestFalse(TEXT("Analog mappings rejected"), Settings.Validate(Diagnostic));
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeQTESequenceTest, "IronicRPG.Narrative.QTE.SequenceMarkLoopAndReplacement",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeQTESequenceTest::RunTest(const FString&)
{
 for (int32 Case = 0; Case < 2; ++Case)
 {
  FFixture F;
  TStrongObjectPtr<ULevelSequence> Sequence(NewObject<ULevelSequence>());
  TStrongObjectPtr<ULevelSequence> Next(NewObject<ULevelSequence>());
  for (auto* Asset : { Sequence.Get(), Next.Get() })
  {
   Asset->Initialize(); Asset->GetMovieScene()->SetTickResolutionDirectly(FFrameRate(24000, 1));
   Asset->GetMovieScene()->SetPlaybackRange(0, 48000);
  }
  FMovieSceneMarkedFrame Start(FFrameNumber(12000)); Start.Label = TEXT("LoopStart");
  FMovieSceneMarkedFrame End(FFrameNumber(36000)); End.Label = TEXT("LoopEnd");
  Sequence->GetMovieScene()->AddMarkedFrame(Start); Sequence->GetMovieScene()->AddMarkedFrame(End);
  auto* Rules = NewObject<UNarrativeSequenceMarks>(Sequence.Get());
  Sequence->AddAssetUserData(Rules);
  FNarrativeMarkRule Handoff; Handoff.MarkID = TEXT("LoopStart"); Handoff.bAdvanceDialogueOnReach = true;
  FNarrativeMarkRule Loop; Loop.MarkID = TEXT("LoopEnd"); Loop.JumpToMarkID = TEXT("LoopStart");
  Rules->Rules = { Handoff, Loop };
  auto* Info = NewObject<UNarrativeCutsceneNodeInfo>(); Info->Cutscene = Sequence.Get(); Info->CallableBindingName = TEXT("TestSequenceEvent");
  auto* Cut = F.Node(Info);
  auto* QTE = F.QTE(10.f);
  F.Component->bEnableDialogueCamera = true;
  if (Case == 1)
  {
   auto& Shot = CastChecked<UNarrativeQTENodeInfo>(QTE->NodeInfo)->CameraShot;
   Shot.Mode = EDialogueCameraMode::Actor; Shot.Target = EDialogueCameraTarget::Player;
  }
  auto* Replacement = NewObject<UNarrativeCutsceneNodeInfo>(); Replacement->Cutscene = Next.Get();
  Replacement->CallableBindingName = TEXT("TestSequenceEvent");
  auto* B = F.Node(Replacement);
  F.Link(F.Graph->EntryNode, Cut); F.Link(Cut, QTE); F.Link(QTE, B);
  TestTrue(TEXT("Sequence session starts"), F.Begin());
  TStrongObjectPtr<UNarrativeRuntimeTestDialogue> Session(Cast<UNarrativeRuntimeTestDialogue>(F.Component->GetActiveDialogue()));
  TestEqual(TEXT("Started notification"), Session->NodeEvents[0], FString(TEXT("Sequence:0:None")));
  TStrongObjectPtr<ULevelSequencePlayer> A(F.Component->GetActiveSequencePlayer());
  if (!TestTrue(TEXT("Initial sequence player"), bool(A))) { return false; }
  A->Update(0.6f);
  if (auto Runner = A->GetEvaluationTemplate().GetRunner()) { Runner->Flush(); }
  F.Tick(); F.Tick();
  TestEqual(TEXT("Mark hands graph to QTE"), F.Component->GetPlaybackState(), ENarrativePlaybackState::WaitingForQTE);
  TestEqual(TEXT("Camera policy retains or releases loop"), F.Component->IsSequenceIdleLooping(), Case == 0);
  if (Case == 0)
  {
   A->Update(1.1f);
   if (auto Runner = A->GetEvaluationTemplate().GetRunner()) { Runner->Flush(); }
   F.Tick();
   TestTrue(TEXT("Background jump retains original player"), F.Component->GetActiveSequencePlayer() == A.Get() && A->IsPlaying());
   TestEqual(TEXT("Loop does not present QTE again"), F.QTEObserver->ReadyCount, 1);
  }
  else { TestFalse(TEXT("New actor shot stops background"), A->IsPlaying()); }
  F.Key(EKeys::SpaceBar); F.Tick();
  auto* Current = F.Component->GetActiveSequencePlayer();
  TestTrue(TEXT("Success replaces loop with next sequence"), Current && Current != A.Get());
  TestFalse(TEXT("Old player stopped"), A->IsPlaying());
  TestEqual(TEXT("Handoff uses triggering mark"), Session->NodeEvents[1], FString(TEXT("Sequence:1:LoopStart")));
  TestEqual(TEXT("Loop does not duplicate notifications"), Session->NodeEvents.Num(), 4);
  TestEqual(TEXT("Replaced loop reports cancellation, not natural completion"), Session->NodeEvents[2], FString(TEXT("Sequence:3:None")));
  F.Component->StopDialogue();
  TestEqual(TEXT("Current replacement cancellation once"), Session->NodeEvents.Num(), 5);
 }
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeQTEFocusedTest, "IronicRPG.Narrative.QTE.FocusedGateAndAutoWait",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeQTEFocusedTest::RunTest(const FString&)
{
 for (int32 Case = 0; Case < 2; ++Case)
 {
  FFixture F; auto* Node = F.Challenge();
  Node->OnNodeStarted.AddDynamic(F.Observer.Get(), &UNarrativeRuntimeObserver::NodeEvent);
  F.Observer->OnNodeEvent = [&]
  {
   F.Component->SetAdvanceMode(EDialogueAdvanceMode::Auto);
   if (Case == 1) { F.Component->SetInteractionMode(EDialogueInteractionMode::FreeMovement); }
  };
  F.Begin();
  if (Case == 1)
  {
   TestEqual(TEXT("FreeMovement QTE explicitly fails"), F.Observer->LastReason, ENarrativeEndReason::Failed);
   TestTrue(TEXT("Clear Focused diagnostic"), F.Component->LastDiagnostic.Contains(TEXT("Focused")));
  }
  else
  {
   F.Tick(); F.Tick(0.1f);
   TestEqual(TEXT("Auto still waits for player"), F.QTEObserver->EndCount, 0);
   F.Component->SetInteractionMode(EDialogueInteractionMode::FreeMovement);
   TestEqual(TEXT("Cannot change mode under active QTE"), F.Component->GetInteractionMode(), EDialogueInteractionMode::Focused);
   F.Key(EKeys::SpaceBar); F.Tick();
   TestEqual(TEXT("Auto input succeeds normally"), F.QTEObserver->LastResult, ENarrativeQTEResult::Success);
  }
 }
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeNodeQTEResultsTest, "IronicRPG.Narrative.NodeEvents.QTEResultsAndCancellation",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeNodeQTEResultsTest::RunTest(const FString&)
{
 for (int32 Case = 0; Case < 6; ++Case)
 {
  FFixture F;
  auto* Node = F.Challenge(0.1f, ENarrativeQTEWrongInputPolicy::Fail);
  Node->NodeInfo->CallableBindingName = TEXT("TestQTEEvent");
  if (Case == 5) { Node->NodeInfo->bEnabledInEditor = false; }
  TestTrue(TEXT("Accepted"), F.Begin());
  TStrongObjectPtr<UNarrativeRuntimeTestDialogue> Session(Cast<UNarrativeRuntimeTestDialogue>(F.Component->GetActiveDialogue()));
  F.Tick();
  if (Case == 0) { F.Key(EKeys::SpaceBar); }
  if (Case == 1) { F.Key(EKeys::F); }
  if (Case == 2) { F.Tick(0.2f); }
  if (Case == 3) { F.Component->StopDialogue(); }
  if (Case == 4) { F.Controller->Possess(F.World->SpawnActor<APawn>()); }
  F.Tick(); F.Tick();
  TestEqual(TEXT("Only actual player results notify"), Session->NodeEvents.Num(), Case < 3 ? 1 : 0);
  if (Case < 3)
  {
   const int32 Result = int32(Case == 0 ? ENarrativeQTEResult::Success : Case == 1 ?
    ENarrativeQTEResult::WrongInput : ENarrativeQTEResult::Timeout);
   TestEqual(TEXT("Bool and detailed reason agree"), Session->NodeEvents[0], FString::Printf(TEXT("QTE:%d:%d"), Case == 0, Result));
  }
 }
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeNodeImmediateTest, "IronicRPG.Narrative.NodeEvents.ImmediateNodesAndReentry",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeNodeImmediateTest::RunTest(const FString&)
{
 for (int32 Case = 0; Case < 2; ++Case)
 {
  FFixture F;
  auto* Vars = NewObject<UNarrativeSetVariablesNodeInfo>(); Vars->CallableBindingName = TEXT("TestVariablesEvent");
  FNarrativeVariableAssignment Value; Value.VariableName = TEXT("Score");
  Value.Value.AddProperty(TEXT("Value"), EPropertyBagPropertyType::Int32); Value.Value.SetValueInt32(TEXT("Value"), 42);
  Vars->VariableAssignments.Add(Value);
  auto* Mode = NewObject<UNarrativeInteractionModeNodeInfo>(); Mode->CallableBindingName = TEXT("TestModeEvent");
  Mode->InteractionMode = EDialogueInteractionMode::FreeMovement;
  auto* A = F.Node(Vars); auto* B = F.Node(Mode);
  F.Link(F.Graph->EntryNode, A); F.Link(A, B); F.Link(B, F.Line(TEXT("after")));
  GetMutableDefault<UNarrativeRuntimeTestDialogue>()->OnNotification = [&](UNarrativeRuntimeTestDialogue* Session, FName Kind)
  {
   TestFalse(TEXT("Notification cannot submit another presenter"), F.Component->AdvanceDialogue());
   if (Case == 1 && Kind == TEXT("Variables")) { F.Component->StopDialogue(); CollectGarbage(RF_NoFlags); }
  };
  F.Begin();
  GetMutableDefault<UNarrativeRuntimeTestDialogue>()->OnNotification = {};
  if (Case == 0)
  {
   const auto* Session = CastChecked<UNarrativeRuntimeTestDialogue>(F.Component->GetActiveDialogue());
   TestEqual(TEXT("Two applied events"), Session->NodeEvents.Num(), 2);
   TestEqual(TEXT("Variables visible before event"), Session->NodeEvents[0], FString(TEXT("Variables:42")));
   TestEqual(TEXT("Actual previous/new interaction modes"), Session->NodeEvents[1], FString(TEXT("Mode:0:1")));
  }
  else { TestEqual(TEXT("Cancel stops old graph"), F.Observer->LineCount, 0); }
 }
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeNodeFadeTest, "IronicRPG.Narrative.NodeEvents.FadeActualCompletionAndCancellation",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeNodeFadeTest::RunTest(const FString&)
{
 for (int32 Case = 0; Case < 4; ++Case)
 {
  FFixture F;
  auto* Fade = NewObject<UNarrativeFadeNodeInfo>(); Fade->CallableBindingName = TEXT("TestFadeEvent");
  Fade->Playback.Duration = Case == 3 ? 0 : 0.2f; Fade->bWaitForCompletion = Case == 0 || Case == 3;
  auto* Node = F.Node(Fade); F.Link(F.Graph->EntryNode, Node); F.Link(Node, F.Line(TEXT("next")));
  F.Begin();
  TStrongObjectPtr<UNarrativeRuntimeTestDialogue> Session(Cast<UNarrativeRuntimeTestDialogue>(F.Component->GetActiveDialogue()));
  if (Case != 3) { TestEqual(TEXT("Graph handoff is not Fade completion"), Session->NodeEvents.Num(), 0); }
  if (Case == 2) { F.Component->StopDialogue(); }
  else { F.Tick(0.3f); }
  TestEqual(TEXT("Exactly one terminal Fade event"), Session->NodeEvents.Num(), 1);
  TestEqual(TEXT("Terminal reason"), Session->NodeEvents[0], FString::Printf(TEXT("Fade:%d"), int32(Case == 2 ?
   EScreenTransitionResult::Cancelled : EScreenTransitionResult::Completed)));
  if (Case != 2) { TestEqual(TEXT("Graph reaches line once"), F.Observer->LineCount, 1); }
  F.Component->StopDialogue();
  TestEqual(TEXT("No duplicate after covered cleanup"), Session->NodeEvents.Num(), 1);
 }
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeNodeInvalidTest, "IronicRPG.Narrative.NodeEvents.InvalidSignatureAndDisabled",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeNodeInvalidTest::RunTest(const FString&)
{
 for (int32 Case = 0; Case < 2; ++Case)
 {
  FFixture F; auto* Info = NewObject<UNarrativeSetVariablesNodeInfo>();
  Info->CallableBindingName = TEXT("TestInvalidNodeEvent"); Info->bEnabledInEditor = Case == 0;
  auto* Node = F.Node(Info); F.Link(F.Graph->EntryNode, Node); F.Link(Node, F.Line(TEXT("after")));
  F.Begin();
  TestEqual(TEXT("Disabled bypasses invalid event too"), F.Observer->LineCount, Case == 1 ? 1 : 0);
  if (Case == 0)
  {
   TestEqual(TEXT("Bad signature fails clearly"), F.Observer->LastReason, ENarrativeEndReason::Failed);
   TestTrue(TEXT("Event diagnostic"), F.Component->LastDiagnostic.Contains(TEXT("signature")));
  }
 }
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeNodeSequenceFinishTest, "IronicRPG.Narrative.NodeEvents.SequenceNaturalAndExternalStop",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeNodeSequenceFinishTest::RunTest(const FString&)
{
 for (int32 Case = 0; Case < 3; ++Case)
 {
  FFixture F; TStrongObjectPtr<ULevelSequence> Asset(NewObject<ULevelSequence>());
  Asset->Initialize(); Asset->GetMovieScene()->SetTickResolutionDirectly(FFrameRate(24000, 1));
  Asset->GetMovieScene()->SetPlaybackRange(0, 2400);
  auto* Info = NewObject<UNarrativeCutsceneNodeInfo>(); Info->Cutscene = Case == 2 ? nullptr : Asset.Get();
  Info->CallableBindingName = TEXT("TestSequenceEvent");
  auto* Cut = F.Node(Info); F.Link(F.Graph->EntryNode, Cut); F.Link(Cut, F.Line(TEXT("after")));
  TStrongObjectPtr<UNarrativeRuntimeTestDialogue> Session;
  GetMutableDefault<UNarrativeRuntimeTestDialogue>()->OnNotification = [&](UNarrativeRuntimeTestDialogue* Instance, FName)
  { if (!Session) { Session.Reset(Instance); } };
  F.Begin();
  GetMutableDefault<UNarrativeRuntimeTestDialogue>()->OnNotification = {};
  if (Case == 2)
  {
   TestEqual(TEXT("Invalid asset notifies failure once"), Session->NodeEvents.Num(), 1);
   TestEqual(TEXT("Failure phase"), Session->NodeEvents[0], FString(TEXT("Sequence:4:None")));
   TestEqual(TEXT("Configuration failure stops dialogue"), F.Observer->LastReason, ENarrativeEndReason::Failed);
   continue;
  }
  TStrongObjectPtr<ULevelSequencePlayer> Player(F.Component->GetActiveSequencePlayer());
  if (Case == 0)
  {
   Player->Update(0.2f);
   if (auto Runner = Player->GetEvaluationTemplate().GetRunner()) { Runner->Flush(); }
  }
  else { Player->Stop(); }
  F.Tick(); F.Tick();
  TestEqual(TEXT("Started and exactly one terminal notification"), Session->NodeEvents.Num(), 2);
  TestEqual(TEXT("Natural completion differs from cancellation"), Session->NodeEvents[1],
   FString::Printf(TEXT("Sequence:%d:None"), Case == 0 ? 2 : 3));
  Player->OnFinished.Broadcast(); F.Tick();
  TestEqual(TEXT("Retired player cannot send another notification"), Session->NodeEvents.Num(), 2);
 }
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeNodeCameraTest, "IronicRPG.Narrative.NodeEvents.CameraAppliedOnlyOnSuccess",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeNodeCameraTest::RunTest(const FString&)
{
 for (int32 Case = 0; Case < 3; ++Case)
 {
  FFixture F; F.Component->bEnableDialogueCamera = Case != 0;
  auto* Info = NewObject<UNarrativeSetCameraNodeInfo>(); Info->CallableBindingName = TEXT("TestCameraEvent");
  Info->CameraShot.Mode = EDialogueCameraMode::Actor;
  Info->CameraShot.Target = Case == 2 ? EDialogueCameraTarget::Speaker : EDialogueCameraTarget::Player;
  auto* Node = F.Node(Info); F.Link(F.Graph->EntryNode, Node); F.Link(Node, F.Line(TEXT("after")));
  F.Begin();
  const auto* Session = CastChecked<UNarrativeRuntimeTestDialogue>(F.Component->GetActiveDialogue());
  TestEqual(TEXT("Only successful application notifies"), Session->NodeEvents.Num(), Case == 1 ? 1 : 0);
  TestEqual(TEXT("Retains existing nonfatal camera policy"), F.Observer->LineCount, 1);
 }
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeNodeFadeFailureTest, "IronicRPG.Narrative.NodeEvents.FadeFailureAndCompletionReentry",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeNodeFadeFailureTest::RunTest(const FString&)
{
 for (int32 Case = 0; Case < 2; ++Case)
 {
  FFixture F; auto* Fade = NewObject<UNarrativeFadeNodeInfo>(); Fade->CallableBindingName = TEXT("TestFadeEvent");
  Fade->Playback.Duration = 0.1f; Fade->bWaitForCompletion = false;
  if (Case == 0)
  {
   Fade->StyleOverride = NewObject<UDialogueTransitionStyle>(Fade);
   Fade->StyleOverride->Appearance.Mode = EScreenTransitionRenderMode::Widget;
  }
  TArray<FString> Results;
  GetMutableDefault<UNarrativeRuntimeTestDialogue>()->OnNotification = [&](UNarrativeRuntimeTestDialogue* Session, FName Kind)
  {
   Results.Add(Session->NodeEvents.Last());
   if (Case == 1) { F.Component->StopDialogue(); CollectGarbage(RF_NoFlags); }
  };
  auto* Node = F.Node(Fade); F.Link(F.Graph->EntryNode, Node); F.Link(Node, F.Line(TEXT("after")));
  F.Begin(); F.Tick(0.2f); F.Tick();
  GetMutableDefault<UNarrativeRuntimeTestDialogue>()->OnNotification = {};
  TestEqual(TEXT("One fade notification"), Results.Num(), 1);
  if (Results.Num() == 1)
  { TestEqual(TEXT("Correct result"), Results[0], FString::Printf(TEXT("Fade:%d"), int32(Case == 0 ?
    EScreenTransitionResult::Failed : EScreenTransitionResult::Completed))); }
  TestEqual(TEXT("Failure or explicit callback cancellation"), F.Observer->LastReason,
   Case == 0 ? ENarrativeEndReason::Failed : ENarrativeEndReason::Cancelled);
  TestEqual(TEXT("One terminal dialogue event"), F.Observer->EndCount, 1);
 }
 return true;
}

namespace NarrativeQTETests
{
 struct FSequenceWindowFixture : FFixture
 {
  TStrongObjectPtr<ULevelSequence> Asset{ NewObject<ULevelSequence>() };
  UNarrativeQTENodeInfo* Info = nullptr;
  UNarrativeRuntimeNode* ChallengeNode = nullptr;
  bool bEarly = false;

  FSequenceWindowFixture(bool Early = false, bool Loop = false, bool AtPlaybackEnd = false, bool FrameLocked = false)
   : bEarly(Early)
  {
   Asset->Initialize();
   auto* Scene = Asset->GetMovieScene();
   Scene->SetTickResolutionDirectly(FFrameRate(24000, 1)); Scene->SetDisplayRate(FFrameRate(24, 1));
   Scene->SetPlaybackRange(0, AtPlaybackEnd ? 36000 : 48000);
   if (FrameLocked) { Scene->SetEvaluationType(EMovieSceneEvaluationType::FrameLocked); }
   if (Early) { FMovieSceneMarkedFrame Mark(FFrameNumber(0)); Mark.Label = TEXT("Handoff"); Scene->AddMarkedFrame(Mark); }
   FMovieSceneMarkedFrame Start(FFrameNumber(12000)); Start.Label = TEXT("QTE_Start"); Scene->AddMarkedFrame(Start);
   FMovieSceneMarkedFrame End(FFrameNumber(36000)); End.Label = TEXT("QTE_End"); Scene->AddMarkedFrame(End);
   auto* Rules = NewObject<UNarrativeSequenceMarks>(Asset.Get()); Asset->AddAssetUserData(Rules);
   FNarrativeMarkRule Open; Open.MarkID = Early ? TEXT("Handoff") : TEXT("QTE_Start"); Open.bAdvanceDialogueOnReach = true;
   Rules->Rules.Add(Open);
   if (Loop)
   {
    FNarrativeMarkRule Close; Close.MarkID = TEXT("QTE_End"); Close.JumpToMarkID = TEXT("QTE_Start"); Rules->Rules.Add(Close);
   }
   ChallengeNode = Challenge(); Info = CastChecked<UNarrativeQTENodeInfo>(ChallengeNode->NodeInfo);
   Info->WindowMode = ENarrativeQTEWindowMode::SequenceMarks; Info->SequenceAsset = Asset.Get();
   Info->StartMarkID = TEXT("QTE_Start"); Info->EndMarkID = TEXT("QTE_End");
   Info->TimeLimit = 0.0001f; Info->CallableBindingName = TEXT("TestQTEEvent");
   auto* CutInfo = NewObject<UNarrativeCutsceneNodeInfo>(); CutInfo->Cutscene = Asset.Get();
   auto* Cut = Node(CutInfo); Link(Graph->EntryNode, Cut); Link(Cut, ChallengeNode);
  }
  ULevelSequencePlayer* Source() const { return Component->GetActiveSequencePlayer(); }
  void Evaluate(float Delta)
  {
   TStrongObjectPtr<ULevelSequencePlayer> ScenePlayer(Source());
   if (ScenePlayer && ScenePlayer->IsPlaying())
   {
    ScenePlayer->Update(Delta);
    if (auto Runner = ScenePlayer->GetEvaluationTemplate().GetRunner()) { Runner->Flush(); }
   }
  }
  bool Enter()
  {
   const bool Accepted = Begin();
   if (!bEarly)
   {
    if (Asset->GetMovieScene()->GetEvaluationType() == EMovieSceneEvaluationType::FrameLocked)
    {
     // Synchronous automation does not advance engine display frames; use the native mark/pause event path.
     Seek(12000); Source()->Pause();
     if (auto Runner = Source()->GetEvaluationTemplate().GetRunner()) { Runner->Flush(); }
    }
    else { Evaluate(0.6f); }
   }
   Tick(); Tick();
   return Accepted;
  }
  void Seek(int32 TickFrame)
  {
   auto* ScenePlayer = Source();
   const FFrameTime Position = FFrameRate::TransformTime(FFrameTime(TickFrame), FFrameRate(24000, 1), ScenePlayer->GetFrameRate());
   ScenePlayer->SetPlaybackPosition(FMovieSceneSequencePlaybackParams(Position, EUpdatePositionMethod::Jump));
   if (auto Runner = ScenePlayer->GetEvaluationTemplate().GetRunner()) { Runner->Flush(); }
  }
 };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQTESequenceWindowResultsTest, "IronicRPG.Narrative.QTE.SequenceWindow.ResultsAndExclusiveDeadline",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQTESequenceWindowResultsTest::RunTest(const FString&)
{
 for (int32 Case = 0; Case < 4; ++Case)
 {
  FSequenceWindowFixture F; TestTrue(TEXT("Accepted"), F.Enter());
  TestEqual(TEXT("Waiting on bound Sequence"), F.Component->GetPlaybackState(), ENarrativePlaybackState::WaitingForQTE);
  TestTrue(TEXT("Start is included"), F.Component->GetQTEView().bWindowOpen);
  TestTrue(TEXT("Timeline duration replaces hidden TimeLimit"), FMath::IsNearlyEqual(F.Component->GetQTEView().TimeLimit, 1.f));
  if (Case == 0) { F.Key(EKeys::SpaceBar); }
  if (Case == 1) { F.Seek(35999); F.Key(EKeys::SpaceBar); }
  if (Case == 2) { F.Seek(36000); F.Key(EKeys::SpaceBar); }
  if (Case == 3) { F.Seek(40000); F.Key(EKeys::SpaceBar); }
  F.Tick(); F.Tick();
  TestEqual(TEXT("Deadline determines result"), F.QTEObserver->LastResult,
   Case < 2 ? ENarrativeQTEResult::Success : ENarrativeQTEResult::Timeout);
  TestEqual(TEXT("Exactly one result"), F.QTEObserver->EndCount, 1);
  TestEqual(TEXT("Correct graph output"), F.Component->GetCurrentLine().DialogueText.ToString(),
   FString(Case < 2 ? TEXT("success") : TEXT("failed")));
 }
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQTESequenceWindowClockTest, "IronicRPG.Narrative.QTE.SequenceWindow.SequenceClockAndRate",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQTESequenceWindowClockTest::RunTest(const FString&)
{
 for (bool Locked : { false, true })
 {
  FSequenceWindowFixture F(false, false, false, Locked); F.Enter();
  TestEqual(TEXT("Reached the actual QTE node"), F.Component->GetPlaybackState(), ENarrativePlaybackState::WaitingForQTE);
  TestTrue(TEXT("Input UI is ready"), F.Component->GetQTEView().bReady);
  F.Source()->Pause();
  const auto PausedFrame = F.Source()->GetCurrentTime().Time;
  F.Tick(2.f);
  TestEqual(TEXT("Paused LS frame remains fixed while World time passes"), F.Source()->GetCurrentTime().Time, PausedFrame);
  TestEqual(TEXT("World deadline is ignored"), F.QTEObserver->EndCount, 0);
  F.Source()->Play(); F.Source()->SetPlayRate(2.f);
  if (Locked) { F.Seek(24000); }
  else { F.Evaluate(0.2f); }
  F.Tick();
  const auto Actual = F.Source()->GetCurrentTime();
  const float ExpectedRemaining = FMath::Clamp(float(1.5 - Actual.Time.AsDecimal() / Actual.Rate.AsDecimal()), 0.f, 1.f);
  TestTrue(TEXT("QTE remaining follows actual Sequence at changed play rate"),
   FMath::IsNearlyEqual(F.Component->GetQTEView().RemainingTime, ExpectedRemaining, 0.001f));
  if (Locked)
  {
   TestEqual(TEXT("Locked source uses display-frame units"), Actual.Rate, FFrameRate(24, 1));
   TestTrue(TEXT("Locked mark positions convert to timeline seconds"), FMath::IsNearlyEqual(ExpectedRemaining, 0.5f, 0.05f));
  }
  F.Source()->Pause(); F.Tick(2.f);
  const float PausedTime = F.Component->GetQTEView().RemainingTime;
  TestTrue(TEXT("Externally paused source suspends input"), F.Component->GetQTEView().bSuspended);
  F.Key(EKeys::SpaceBar); F.Tick();
  TestEqual(TEXT("Cannot answer while Sequence is paused"), F.QTEObserver->EndCount, 0);
  TestTrue(TEXT("Paused deadline stays fixed"), FMath::IsNearlyEqual(F.Component->GetQTEView().RemainingTime, PausedTime));
  F.Source()->Play(); F.Key(EKeys::SpaceBar, false); F.Key(EKeys::SpaceBar); F.Tick();
  TestEqual(TEXT("Fresh resumed input succeeds"), F.QTEObserver->LastResult, ENarrativeQTEResult::Success);
 }
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQTESequenceWindowEarlyTest, "IronicRPG.Narrative.QTE.SequenceWindow.PreWindowInputAndFreshPress",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQTESequenceWindowEarlyTest::RunTest(const FString&)
{
 FSequenceWindowFixture F(true); F.Enter();
 TestFalse(TEXT("Waiting before declared start"), F.Component->GetQTEView().bWindowOpen);
 F.Key(EKeys::SpaceBar); F.Tick();
 TestEqual(TEXT("Early input is not buffered"), F.QTEObserver->EndCount, 0);
 F.Seek(12000); F.Tick(); F.Key(EKeys::SpaceBar); F.Tick();
 TestTrue(TEXT("Window opens at its start"), F.Component->GetQTEView().bWindowOpen);
 TestEqual(TEXT("Holding early key does not pass"), F.QTEObserver->EndCount, 0);
 F.Key(EKeys::SpaceBar, false); F.Key(EKeys::SpaceBar); F.Tick();
 TestEqual(TEXT("New press passes"), F.QTEObserver->LastResult, ENarrativeQTEResult::Success);
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQTESequenceWindowModalTest, "IronicRPG.Narrative.QTE.SequenceWindow.ModalPauseAndEndJump",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQTESequenceWindowModalTest::RunTest(const FString&)
{
 FSequenceWindowFixture F(false, true); F.Enter();
 TStrongObjectPtr<ULevelSequencePlayer> Source(F.Source());
 auto* Modal = F.UI->PushWidget(ERPGUILayer::System, UNarrativeRuntimeDefaultWidget::StaticClass(), FRPGUIOpenArgs(), true);
 F.Tick(); TestTrue(TEXT("QTE pauses its exact source under modal"), Source->IsPaused());
 F.Tick(3.f); TestEqual(TEXT("Modal does not consume deadline"), F.QTEObserver->EndCount, 0);
 F.UI->RemoveWidget(ERPGUILayer::System, Modal); F.Tick();
 TestTrue(TEXT("Source resumes after modal"), Source->IsPlaying());
 F.Evaluate(1.1f); F.Tick(); F.Tick(); F.Tick();
 TestEqual(TEXT("End mark jump cannot extend window"), F.QTEObserver->LastResult, ENarrativeQTEResult::Timeout);
 TestEqual(TEXT("One result after jump"), F.QTEObserver->EndCount, 1);
 TestTrue(TEXT("Original mark-routing loop survives owned pause"), F.Component->GetActiveSequencePlayer() == Source.Get() && Source->IsPlaying());
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQTESequenceWindowRetireTest, "IronicRPG.Narrative.QTE.SequenceWindow.NaturalEndAndQueuedSuccess",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQTESequenceWindowRetireTest::RunTest(const FString&)
{
 for (bool AcceptedInput : { false, true })
 {
  FSequenceWindowFixture F(false, false, true); F.Enter();
  if (AcceptedInput) { F.Key(EKeys::SpaceBar); }
  F.Evaluate(1.2f); F.Tick(); F.Tick();
  TestEqual(TEXT("Natural source retirement preserves accepted result"), F.QTEObserver->LastResult,
   AcceptedInput ? ENarrativeQTEResult::Success : ENarrativeQTEResult::Timeout);
  TestEqual(TEXT("Natural end resolves once"), F.QTEObserver->EndCount, 1);
 }
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQTESequenceWindowCancelTest, "IronicRPG.Narrative.QTE.SequenceWindow.ExternalStopBackwardsAndReverse",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQTESequenceWindowCancelTest::RunTest(const FString&)
{
 for (int32 Case = 0; Case < 3; ++Case)
 {
  FSequenceWindowFixture F; F.Enter();
  if (Case == 0) { F.Source()->Stop(); }
  if (Case == 1) { F.Seek(24000); F.Seek(12000); }
  if (Case == 2) { F.Source()->PlayReverse(); }
  F.Tick(); F.Tick();
  TestEqual(TEXT("Source changes are cancellation, not player failure"), F.QTEObserver->LastResult, ENarrativeQTEResult::Cancelled);
  TestEqual(TEXT("No gameplay branch"), F.Observer->LineCount, 0);
 }
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQTESequenceWindowIdentityTest, "IronicRPG.Narrative.QTE.SequenceWindow.AssetAndInstanceIdentity",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQTESequenceWindowIdentityTest::RunTest(const FString&)
{
 {
  FSequenceWindowFixture F; F.Info->SequenceAsset = NewObject<ULevelSequence>(); F.Info->SequenceAsset->Initialize();
  F.Info->SequenceAsset->GetMovieScene()->SetPlaybackRange(0, 48000);
  for (const auto& Mark : F.Asset->GetMovieScene()->GetMarkedFrames()) { F.Info->SequenceAsset->GetMovieScene()->AddMarkedFrame(Mark); }
  F.Enter(); TestEqual(TEXT("Same labels in different asset are rejected"), F.Observer->LastReason, ENarrativeEndReason::Failed);
 }
 {
  FSequenceWindowFixture F; F.Enter();
  ALevelSequenceActor* Actor = nullptr;
  TStrongObjectPtr<ULevelSequencePlayer> Other(ULevelSequencePlayer::CreateLevelSequencePlayer(F.World, F.Asset.Get(),
   FMovieSceneSequencePlaybackSettings(), Actor));
  Other->Play(); Other->SetPlaybackPosition(FMovieSceneSequencePlaybackParams(1.6f, EUpdatePositionMethod::Jump));
  if (auto Runner = Other->GetEvaluationTemplate().GetRunner()) { Runner->Flush(); }
  F.Tick(); TestEqual(TEXT("Another player of same asset cannot close this window"), F.QTEObserver->EndCount, 0);
  F.Key(EKeys::SpaceBar); F.Tick(); TestEqual(TEXT("Original player still owns QTE"), F.QTEObserver->LastResult, ENarrativeQTEResult::Success);
  Other->Stop(); if (Actor) { Actor->Destroy(); }
 }
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQTESequenceWindowWrongInputTest, "IronicRPG.Narrative.QTE.SequenceWindow.WrongInputPolicy",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQTESequenceWindowWrongInputTest::RunTest(const FString&)
{
 for (bool Fail : { false, true })
 {
  FSequenceWindowFixture F; F.Info->WrongInputPolicy = Fail ? ENarrativeQTEWrongInputPolicy::Fail : ENarrativeQTEWrongInputPolicy::Ignore;
  F.Enter(); F.Key(EKeys::F); F.Tick();
  if (!Fail)
  {
   TestEqual(TEXT("Ignored wrong input keeps window open"), F.QTEObserver->EndCount, 0);
   F.Seek(36000); F.Tick(); F.Tick();
  }
  TestEqual(TEXT("Correct failure reason"), F.QTEObserver->LastResult,
   Fail ? ENarrativeQTEResult::WrongInput : ENarrativeQTEResult::Timeout);
 }
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQTESequenceWindowConfigTest, "IronicRPG.Narrative.QTE.SequenceWindow.ConfigurationValidation",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQTESequenceWindowConfigTest::RunTest(const FString&)
{
 FSequenceWindowFixture F; FString Diagnostic;
 TestTrue(TEXT("Valid asset window"), F.Info->ValidateQTE(Diagnostic));
 F.Info->EndMarkID = F.Info->StartMarkID;
 TestFalse(TEXT("Empty/reversed range rejected"), F.Info->ValidateQTE(Diagnostic));
 F.Info->EndMarkID = TEXT("Missing");
 TestFalse(TEXT("Missing mark rejected"), F.Info->ValidateQTE(Diagnostic));
 F.Info->EndMarkID = TEXT("QTE_End"); F.Info->CameraShot.Mode = EDialogueCameraMode::Actor;
 F.Info->CameraShot.Target = EDialogueCameraTarget::Player;
 TestFalse(TEXT("Window cannot release its own source camera"), F.Info->ValidateQTE(Diagnostic));
 F.Info->CameraShot.Mode = EDialogueCameraMode::KeepCurrent;
 auto* Rules = CastChecked<UNarrativeSequenceMarks>(F.Asset->GetAssetUserDataOfClass(UNarrativeSequenceMarks::StaticClass()));
 Rules->Rules[0].JumpToMarkID = TEXT("QTE_End");
 TestFalse(TEXT("Jump inside window is rejected"), F.Info->ValidateQTE(Diagnostic));
 Rules->Rules[0].JumpToMarkID = NAME_None;
 F.Graph->EntryNode->OutputPins[0]->Connection = F.ChallengeNode->InputPin;
 F.Begin();
 TestEqual(TEXT("Selecting an asset does not spawn a second player"), F.Observer->LastReason, ENarrativeEndReason::Failed);
 TestTrue(TEXT("Missing retained player diagnostic"), F.Component->LastDiagnostic.Contains(TEXT("retained PlaySequence")));
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQTESequenceWindowUnreadyTest, "IronicRPG.Narrative.QTE.SequenceWindow.UnreadyUIStillExpires",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQTESequenceWindowUnreadyTest::RunTest(const FString&)
{
 FSequenceWindowFixture F;
 F.UI->PushWidget(ERPGUILayer::System, UNarrativeRuntimeDefaultWidget::StaticClass(), FRPGUIOpenArgs(), true);
 F.Enter();
 TestEqual(TEXT("Hidden initial UI has not opened input"), F.QTEObserver->ReadyCount, 0);
 F.Evaluate(1.1f); F.Tick(); F.Tick();
 TestEqual(TEXT("UI readiness does not extend Sequence deadline"), F.QTEObserver->LastResult, ENarrativeQTEResult::Timeout);
 return true;
}

namespace SharedInputCaptureTests
{
 struct FFixture : NarrativeQTETests::FFixture
 {
  FGuid Handle;
  FDelegateHandle Listener;
  TArray<FTaggedInputEvent> Captured;
  TArray<FTaggedInputEvent> Routed;
 public:
  FFixture()
  {
   UI->RequestUIControl(Observer.Get());
   auto* Page = UI->PushWidget(ERPGUILayer::Modal, UNarrativeQTEWidget::StaticClass(), FRPGUIOpenArgs(), true);
   QTEInputSettings().MappingContext->MapKey(QTEInputSettings().Bindings[0].Action, EKeys::Enter);
   Listener = ASC->RegisterInputEventListener(Observer.Get(), FTaggedInputEventListener::CreateLambda([this](const auto& Event)
   { Routed.Add(Event); return EInputRouteResult::Consumed; }), 1000);
   FString Diagnostic;
   Handle = UI->AcquireTaggedInputCapture(Observer.Get(), Page, QTEInputSettings(),
    FOnCapturedInputEvent::CreateLambda([this](const auto& Event) { Captured.Add(Event); ASC->RouteInputEvent(Event); }), Diagnostic);
  }
  FTaggedInputCaptureSettings& QTEInputSettings() { return Component->QTEInputSettings; }
  ~FFixture()
  {
   UI->ReleaseTaggedInputCapture(Handle);
   ASC->CancelInputEvents(Handle);
   ASC->UnregisterInputEventListener(Listener);
   UI->CloseAllMenus();
   UI->ReleaseUIControl(Observer.Get());
  }
 };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSharedInputCapturePhases, "IronicRPG.Narrative.QTE.SharedInput.CapturePhasesAndMultipleKeys",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSharedInputCapturePhases::RunTest(const FString&)
{
 SharedInputCaptureTests::FFixture F;
 TestTrue(TEXT("Acquires event capture"), F.Handle.IsValid());
 F.Key(EKeys::SpaceBar);
 F.Key(EKeys::SpaceBar, true, true);
 F.Key(EKeys::Enter);
 F.Key(EKeys::SpaceBar, false);
 F.Key(EKeys::Enter, false);
 if (!TestEqual(TEXT("Two distinct physical presses and two terminals; no Repeat"), F.Captured.Num(), 4)) { return false; }
 TestEqual(TEXT("All phases reach the same ASC interface"), F.Routed.Num(), 4);
 TestTrue(TEXT("Capture scope becomes event source"), F.Captured[0].SourceID == F.Handle);
 TestTrue(TEXT("Keys sharing one Tag retain separate press identities"), F.Captured[0].PressID != F.Captured[1].PressID);
 TestTrue(TEXT("First release pairs first physical key"), F.Captured[0].PressID == F.Captured[2].PressID);
 TestTrue(TEXT("Second release pairs second physical key"), F.Captured[1].PressID == F.Captured[3].PressID);
 TestEqual(TEXT("Actual release is exposed"), F.Routed.Last().Phase, ETaggedInputPhase::Released);
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSharedInputCaptureCancellation, "IronicRPG.Narrative.QTE.SharedInput.ModalPauseFocusAndRelease",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSharedInputCaptureCancellation::RunTest(const FString&)
{
 SharedInputCaptureTests::FFixture F;
 F.Key(EKeys::SpaceBar);
 auto* Modal = F.UI->PushWidget(ERPGUILayer::System, UNarrativeQTEWidget::StaticClass(), FRPGUIOpenArgs(), true);
 if (!TestEqual(TEXT("Modal immediately cancels held capture"), F.Captured.Num(), 2)) { return false; }
 TestEqual(TEXT("Cancellation reaches ASC"), F.Routed.Last().Phase, ETaggedInputPhase::Cancelled);
 F.UI->RemoveWidget(ERPGUILayer::System, Modal);
 F.Key(EKeys::SpaceBar, true, true);
 TestEqual(TEXT("Returning to page does not rearm held input"), F.Captured.Num(), 2);
 F.Key(EKeys::SpaceBar, false);
 F.Key(EKeys::SpaceBar);
 auto* Pauser = F.World->SpawnActor<APlayerState>();
 F.World->GetWorldSettings()->SetPauserPlayerState(Pauser);
 F.Key(EKeys::F);
 TestEqual(TEXT("World pause cancels previous held input"), F.Captured.Num(), 4);
 F.World->GetWorldSettings()->SetPauserPlayerState(nullptr);
 F.Key(EKeys::SpaceBar, false);
 F.Key(EKeys::F, false);
 F.Key(EKeys::SpaceBar);
 F.UI->RouteTaggedCaptureKey(nullptr, EKeys::F, true, false, false);
 TestEqual(TEXT("Focus loss cancels the previously held press"), F.Captured.Num(), 6);
 F.Key(EKeys::SpaceBar, false);
 F.Key(EKeys::F, false);
 F.Key(EKeys::SpaceBar);
 const auto LastPress = F.Captured.Last().PressID;
 F.UI->ReleaseTaggedInputCapture(F.Handle);
 TestEqual(TEXT("Release closes outstanding press"), F.Captured.Last().Phase, ETaggedInputPhase::Cancelled);
 TestTrue(TEXT("Release uses the original press identity"), F.Captured.Last().PressID == LastPress);
 const int32 Count = F.Captured.Num();
 F.UI->ReleaseTaggedInputCapture(F.Handle);
 TestEqual(TEXT("Double release cannot notify twice"), F.Captured.Num(), Count);
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSharedInputQTECompatibility, "IronicRPG.Narrative.QTE.SharedInput.PressResultSurvivesRelease",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSharedInputQTECompatibility::RunTest(const FString&)
{
 NarrativeQTETests::FFixture F;
 F.Challenge();
 TArray<FTaggedInputEvent> Seen;
 const auto Listener = F.ASC->RegisterInputEventListener(F.Observer.Get(), FTaggedInputEventListener::CreateLambda([&](const auto& Event)
 { Seen.Add(Event); return EInputRouteResult::PassThrough; }), 1100);
 F.Begin(); F.Tick();
 F.Key(EKeys::SpaceBar);
 F.Key(EKeys::SpaceBar, false);
 TestEqual(TEXT("Both QTE capture phases use ASC"), Seen.Num(), 2);
 F.Tick();
 TestEqual(TEXT("Release does not override queued success"), F.QTEObserver->LastResult, ENarrativeQTEResult::Success);
 TestEqual(TEXT("Graph success branch unchanged"), F.Component->GetCurrentLine().DialogueText.ToString(), FString(TEXT("success")));
 TestEqual(TEXT("One result only"), F.QTEObserver->EndCount, 1);
 F.ASC->UnregisterInputEventListener(Listener);
 return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQTEMashTime, "IronicRPG.Narrative.QTE.Modes.MashFreshPressAndProgress",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQTEMashTime::RunTest(const FString&)
{
 FFixture F; auto* Info = CastChecked<UNarrativeQTENodeInfo>(F.Challenge()->NodeInfo);
 Info->Input.InputMode = ETaggedInputChallengeMode::Mash; Info->Input.Mash.GainPerPress = 1.0 / 3;
 F.Component->QTEInputSettings.MappingContext->MapKey(F.Component->QTEInputSettings.Bindings[0].Action, EKeys::Enter);
 F.Begin(); F.Tick();
 F.Key(EKeys::SpaceBar); F.Key(EKeys::SpaceBar, true, true); F.Key(EKeys::Enter);
 TestEqual(TEXT("Multiple held keys and Repeat count once"), F.Component->GetQTEView().InputProgress.PressCount, 1);
 F.Key(EKeys::SpaceBar, false); F.Key(EKeys::Enter, false);
 F.Key(EKeys::F); F.Key(EKeys::F, false);
 F.Key(EKeys::SpaceBar); F.Key(EKeys::SpaceBar, false);
 TestEqual(TEXT("Native view exposes completion progress"), F.Component->GetQTEView().InputProgress.PressCount, 2);
 TestTrue(TEXT("Completion separate from remaining deadline"), F.Component->GetQTEView().InputProgress.Progress > 0.6f);
 F.Key(EKeys::SpaceBar); F.Key(EKeys::SpaceBar, false); F.Tick();
 TestEqual(TEXT("Target count succeeds"), F.QTEObserver->LastResult, ENarrativeQTEResult::Success);
 TestEqual(TEXT("Success branch"), F.Component->GetCurrentLine().DialogueText.ToString(), FString(TEXT("success")));
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQTEHoldTime, "IronicRPG.Narrative.QTE.Modes.HoldResetRetainAndNoRetroactiveCredit",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQTEHoldTime::RunTest(const FString&)
{
 for (auto Policy : { ETaggedInputHoldReleasePolicy::Reset, ETaggedInputHoldReleasePolicy::Retain })
 {
  FFixture F; auto* Info = CastChecked<UNarrativeQTENodeInfo>(F.Challenge(5)->NodeInfo);
  Info->Input.InputMode = ETaggedInputChallengeMode::Hold; Info->Input.RequiredHoldTime = 0.5f; Info->Input.HoldReleasePolicy = Policy;
  F.Begin(); F.Tick(); F.World->Tick(LEVELTICK_TimeOnly, 0.7f); F.Key(EKeys::SpaceBar);
  TestEqual(TEXT("Time before press is not credited"), F.Component->GetQTEView().InputProgress.HeldTime, 0.f);
  F.Tick(0.2f);
  TestTrue(TEXT("Holding contributes active time"), F.Component->GetQTEView().InputProgress.HeldTime >= 0.19f);
  F.Key(EKeys::SpaceBar, false);
  TestTrue(TEXT("Release applies selected policy"), Policy == ETaggedInputHoldReleasePolicy::Retain ?
   F.Component->GetQTEView().InputProgress.HeldTime >= 0.19f : F.Component->GetQTEView().InputProgress.HeldTime == 0);
  F.Key(EKeys::SpaceBar); F.Tick(0.35f); F.Tick();
  if (Policy == ETaggedInputHoldReleasePolicy::Reset)
  {
   TestEqual(TEXT("Reset requires full new hold"), F.QTEObserver->EndCount, 0); F.Tick(0.2f); F.Tick();
  }
  TestEqual(TEXT("Hold succeeds"), F.QTEObserver->LastResult, ENarrativeQTEResult::Success);
 }
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQTEHoldDeadline, "IronicRPG.Narrative.QTE.Modes.HoldExclusiveDeadlineAndHitch",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQTEHoldDeadline::RunTest(const FString&)
{
 for (bool BeforeDeadline : { false, true })
 {
  FFixture F; auto* Info = CastChecked<UNarrativeQTENodeInfo>(F.Challenge(1)->NodeInfo);
  Info->Input.InputMode = ETaggedInputChallengeMode::Hold; Info->Input.RequiredHoldTime = BeforeDeadline ? 0.5f : 1.f;
  // Explicitly allow the hitch: normal World settings clamp a single frame to 0.4 seconds.
  F.World->GetWorldSettings()->MaxUndilatedFrameTime = 1.5f;
  F.Begin(); F.Tick(); F.Key(EKeys::SpaceBar); F.Tick(1.1f);
  TestTrue(TEXT("Fixture actually advances the requested hitch"), F.World->GetDeltaSeconds() > 1.f); F.Tick();
  TestEqual(TEXT("Sample crossing both thresholds respects their order"), F.QTEObserver->LastResult,
   BeforeDeadline ? ENarrativeQTEResult::Success : ENarrativeQTEResult::Timeout);
 }
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQTEHoldSuspension, "IronicRPG.Narrative.QTE.Modes.HoldModalAndWorldPause",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQTEHoldSuspension::RunTest(const FString&)
{
 for (bool ModalCase : { false, true })
 {
  FFixture F; auto* Info = CastChecked<UNarrativeQTENodeInfo>(F.Challenge(5)->NodeInfo);
  Info->Input.InputMode = ETaggedInputChallengeMode::Hold; Info->Input.RequiredHoldTime = 0.5f;
  F.Begin(); F.Tick(); F.Key(EKeys::SpaceBar); F.Tick(0.2f);
  UWidgetBase* Modal = nullptr;
  if (ModalCase) { Modal = F.UI->PushWidget(ERPGUILayer::System, UNarrativeQTEWidget::StaticClass(), FRPGUIOpenArgs(), true); }
  else { F.World->GetWorldSettings()->SetPauserPlayerState(F.World->SpawnActor<APlayerState>()); }
  F.Tick(); F.Tick(2.f);
  TestEqual(TEXT("Suspension cannot finish hold"), F.QTEObserver->EndCount, 0);
  TestEqual(TEXT("Reset on suspension"), F.Component->GetQTEView().InputProgress.HeldTime, 0.f);
  if (ModalCase) { F.UI->RemoveWidget(ERPGUILayer::System, Modal); }
  else { F.World->GetWorldSettings()->SetPauserPlayerState(nullptr); }
  F.Tick(); F.Key(EKeys::SpaceBar, true, true); F.Tick(0.3f); F.Tick(0.3f);
  TestEqual(TEXT("Held key cannot resume itself"), F.QTEObserver->EndCount, 0);
  F.Key(EKeys::SpaceBar, false); F.Key(EKeys::SpaceBar); F.Tick(0.3f); F.Tick(0.3f); F.Tick();
  TestEqual(TEXT("Fresh press can finish after suspension"), F.QTEObserver->LastResult, ENarrativeQTEResult::Success);
 }
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQTEModesSequence, "IronicRPG.Narrative.QTE.Modes.SequenceMashAndHold",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQTEModesSequence::RunTest(const FString&)
{
 for (bool Hold : { false, true })
 {
  FSequenceWindowFixture F;
  F.Info->Input.InputMode = Hold ? ETaggedInputChallengeMode::Hold : ETaggedInputChallengeMode::Mash;
  F.Info->Input.Mash.GainPerPress = 0.5; F.Info->Input.RequiredHoldTime = 0.25f;
  F.Enter(); F.Key(EKeys::SpaceBar);
  if (Hold)
  {
   F.Evaluate(0.1f); TestTrue(TEXT("Hold follows actual LS position"), F.Component->GetQTEView().InputProgress.HeldTime >= 0.09f);
   F.Source()->Pause(); if (auto Runner = F.Source()->GetEvaluationTemplate().GetRunner()) { Runner->Flush(); }
   F.Tick(); F.Tick(1.f);
   TestEqual(TEXT("External pause adds no hold time"), F.QTEObserver->EndCount, 0);
   F.Source()->Play(); F.Tick(); F.Key(EKeys::SpaceBar, false); F.Key(EKeys::SpaceBar);
   F.Source()->SetPlayRate(2.f); F.Evaluate(0.15f);
  }
  else { F.Key(EKeys::SpaceBar, false); F.Key(EKeys::SpaceBar); }
  F.Tick(); F.Tick();
  TestEqual(TEXT("New input mode succeeds in Mark window"), F.QTEObserver->LastResult, ENarrativeQTEResult::Success);
 }
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQTEHoldSequenceBoundary, "IronicRPG.Narrative.QTE.Modes.SequenceHoldEndSeekAndCancel",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQTEHoldSequenceBoundary::RunTest(const FString&)
{
 for (int32 Case = 0; Case < 5; ++Case)
 {
  FSequenceWindowFixture F(false, Case == 4, Case != 4);
  F.Info->Input.InputMode = ETaggedInputChallengeMode::Hold; F.Info->Input.RequiredHoldTime = (Case == 0 || Case == 4) ? 0.3f : 1.f;
  F.Enter(); F.Key(EKeys::SpaceBar);
  if (Case == 2) { F.Seek(24000); F.Seek(12000); }
  else if (Case == 3) { F.Source()->Stop(); }
  else { F.Evaluate(1.2f); }
  F.Tick(); F.Tick();
  TestEqual(TEXT("Natural end preserves earlier completion; invalid source cancels"), F.QTEObserver->LastResult,
   (Case == 0 || Case == 4) ? ENarrativeQTEResult::Success : Case == 1 ? ENarrativeQTEResult::Timeout : ENarrativeQTEResult::Cancelled);
 }
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQTEModesFailures, "IronicRPG.Narrative.QTE.Modes.TimeoutWrongInputAndStop",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQTEModesFailures::RunTest(const FString&)
{
 for (auto Mode : { ETaggedInputChallengeMode::Mash, ETaggedInputChallengeMode::Hold })
 {
  for (int32 Case = 0; Case < 3; ++Case)
  {
   FFixture F; auto* Info = CastChecked<UNarrativeQTENodeInfo>(F.Challenge(1, ENarrativeQTEWrongInputPolicy::Fail)->NodeInfo);
   Info->Input.InputMode = Mode; Info->Input.RequiredHoldTime = 2;
   F.Begin(); F.Tick(); F.Key(EKeys::SpaceBar);
   if (Case == 0) { for (int32 Frame = 0; Frame < 6; ++Frame) { F.Tick(0.2f); } }
   if (Case == 1) { F.Key(EKeys::F); }
   if (Case == 2) { F.Component->StopDialogue(); }
   F.Tick(); F.Tick();
   TestEqual(TEXT("Shared result contract"), F.QTEObserver->LastResult, Case == 0 ? ENarrativeQTEResult::Timeout :
    Case == 1 ? ENarrativeQTEResult::WrongInput : ENarrativeQTEResult::Cancelled);
   TestEqual(TEXT("One terminal notification"), F.QTEObserver->EndCount, 1);
  }
 }
 return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQTEUntilStandalone, "IronicRPG.Narrative.QTE.EndModes.UntilResolvedWithoutSequence",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQTEUntilStandalone::RunTest(const FString&)
{
 for (auto Mode : { ETaggedInputChallengeMode::Press, ETaggedInputChallengeMode::Mash, ETaggedInputChallengeMode::Hold })
 {
  FFixture F; auto* Info = CastChecked<UNarrativeQTENodeInfo>(F.Challenge()->NodeInfo);
  Info->WindowMode = ENarrativeQTEWindowMode::UntilResolved; Info->TimeLimit = -1;
  Info->StartMarkID = TEXT("Unused"); Info->EndMarkID = TEXT("Unused");
  Info->Input.InputMode = Mode; Info->Input.Mash.GainPerPress = 1.0 / 3; Info->Input.RequiredHoldTime = 1.2f;
  FString Diagnostic; TestTrue(TEXT("No deadline or Marks needed"), Info->ValidateQTE(Diagnostic));
  F.Begin(); F.Tick();
  for (int32 Frame = 0; Frame < 30; ++Frame) { F.Tick(0.2f); }
  const auto View = F.Component->GetQTEView();
  TestFalse(TEXT("No countdown"), View.bHasDeadline);
  TestEqual(TEXT("Hidden legacy time is not interpreted as a deadline"), View.TimeLimit, 0.f);
  TestEqual(TEXT("No remaining deadline"), View.RemainingTime, 0.f);
  TestTrue(TEXT("Effective elapsed time is available"), View.ElapsedTime > 5.f);
  TestTrue(TEXT("Input remains open"), View.bWindowOpen);
  TestEqual(TEXT("Ready page is not subject to preparation timeout"), F.QTEObserver->EndCount, 0);
  F.Key(EKeys::SpaceBar);
  if (Mode == ETaggedInputChallengeMode::Mash)
  {
   F.Key(EKeys::SpaceBar, true, true); F.Key(EKeys::SpaceBar, false);
   TestEqual(TEXT("Repeat does not count"), F.Component->GetQTEView().InputProgress.PressCount, 1);
   F.Key(EKeys::SpaceBar); F.Key(EKeys::SpaceBar, false); F.Key(EKeys::SpaceBar);
  }
  if (Mode == ETaggedInputChallengeMode::Hold)
  { for (int32 Frame = 0; Frame < 7; ++Frame) { F.Tick(0.2f); } }
  F.Tick();
  TestEqual(TEXT("Input result ends an unbounded request"), F.QTEObserver->LastResult, ENarrativeQTEResult::Success);
  TestEqual(TEXT("One result"), F.QTEObserver->EndCount, 1);
  TestEqual(TEXT("One presentation"), F.QTEObserver->ReadyCount, 1);
  TestEqual(TEXT("Original success branch"), F.Component->GetCurrentLine().DialogueText.ToString(), FString(TEXT("success")));
 }
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQTEUntilLoopMash, "IronicRPG.Narrative.QTE.EndModes.LoopMashAndNextSequence",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQTEUntilLoopMash::RunTest(const FString&)
{
 FSequenceWindowFixture F(false, true);
 F.Info->WindowMode = ENarrativeQTEWindowMode::UntilResolved;
 F.Info->Input.InputMode = ETaggedInputChallengeMode::Mash; F.Info->Input.Mash.GainPerPress = 1.0 / 3;
 TStrongObjectPtr<ULevelSequence> Next(NewObject<ULevelSequence>()); Next->Initialize(); Next->GetMovieScene()->SetPlaybackRange(0, 48000);
 auto* CutInfo = NewObject<UNarrativeCutsceneNodeInfo>(); CutInfo->Cutscene = Next.Get();
 F.ChallengeNode->OutputPins[0]->Connection = F.Node(CutInfo)->InputPin;
 F.Enter(); TStrongObjectPtr<ULevelSequencePlayer> Source(F.Source());
 const auto ID = F.Component->GetQTEView().RequestID;
 for (int32 Press = 0; Press < 2; ++Press)
 {
  F.Key(EKeys::SpaceBar); F.Key(EKeys::SpaceBar, false);
  F.Evaluate(1.1f); F.Tick(); F.Tick();
  const auto View = F.Component->GetQTEView();
  TestTrue(TEXT("Native loop retains its exact QTE request"), View.RequestID == ID);
  TestEqual(TEXT("Loop retains earned progress"), View.InputProgress.PressCount, Press + 1);
  TestEqual(TEXT("Loop End Mark is not a QTE deadline"), F.QTEObserver->EndCount, 0);
  TestTrue(TEXT("Same background player resumes"), F.Source() == Source.Get() && Source->IsPlaying());
 }
 F.Key(EKeys::SpaceBar); F.Tick();
 TestEqual(TEXT("Mash completes normally"), F.QTEObserver->LastResult, ENarrativeQTEResult::Success);
 TestEqual(TEXT("No duplicate Graph handoff"), F.QTEObserver->ReadyCount, 1);
 TestEqual(TEXT("One resolution"), F.QTEObserver->EndCount, 1);
 TestTrue(TEXT("Success starts the next Sequence"), F.Source() && F.Source() != Source.Get() && F.Source()->GetSequence() == Next.Get());
 TestFalse(TEXT("Next Sequence releases the old loop"), Source->IsPlaying());
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQTEUntilLoopHold, "IronicRPG.Narrative.QTE.EndModes.HoldAcrossNativeMarkPauses",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQTEUntilLoopHold::RunTest(const FString&)
{
 FSequenceWindowFixture F(false, true);
 F.Info->WindowMode = ENarrativeQTEWindowMode::UntilResolved;
 F.Info->Input.InputMode = ETaggedInputChallengeMode::Hold; F.Info->Input.RequiredHoldTime = 1.2f;
 F.Enter(); F.Key(EKeys::SpaceBar);
 float Previous = 0; int32 Loops = 0;
 while (F.QTEObserver->EndCount == 0 && Loops++ < 20)
 {
  F.Evaluate(1.1f);
  TestFalse(TEXT("Native PlayTo pause is a continuation, not an external suspension"), F.Component->GetQTEView().bSuspended);
  F.Tick(0.1f); F.Tick(0.1f);
  if (F.QTEObserver->EndCount == 0)
  {
   const auto View = F.Component->GetQTEView();
   TestTrue(TEXT("Reset-policy hold remains continuous across loops"), View.InputProgress.HeldTime >= Previous);
   Previous = View.InputProgress.HeldTime;
  }
 }
 TestTrue(TEXT("Hold spans multiple animation loops"), Loops > 2);
 TestEqual(TEXT("World-clock hold can exceed one loop duration"), F.QTEObserver->LastResult, ENarrativeQTEResult::Success);
 TestEqual(TEXT("One resolution across all loops"), F.QTEObserver->EndCount, 1);
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQTEUntilPause, "IronicRPG.Narrative.QTE.EndModes.ExternalPauseAndOwnedModalPause",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQTEUntilPause::RunTest(const FString&)
{
 FSequenceWindowFixture F(false, true);
 F.Info->WindowMode = ENarrativeQTEWindowMode::UntilResolved;
 F.Info->Input.InputMode = ETaggedInputChallengeMode::Hold; F.Info->Input.RequiredHoldTime = 2.f;
 F.Info->Input.HoldReleasePolicy = ETaggedInputHoldReleasePolicy::Retain;
 F.Enter(); TStrongObjectPtr<ULevelSequencePlayer> Source(F.Source());
 F.Key(EKeys::SpaceBar); F.Tick(0.2f);
 Source->Pause(); if (auto Runner = Source->GetEvaluationTemplate().GetRunner()) { Runner->Flush(); }
 F.Tick(); const float Before = F.Component->GetQTEView().ElapsedTime;
 for (int32 Frame = 0; Frame < 5; ++Frame) { F.Tick(0.2f); }
 TestTrue(TEXT("External pause remains externally owned"), Source->IsPaused());
 TestEqual(TEXT("Paused World-clock QTE earns no time"), F.Component->GetQTEView().ElapsedTime, Before);
 TestFalse(TEXT("Pause releases the logical hold"), F.Component->GetQTEView().InputProgress.bInputHeld);
 Source->Play(); F.Tick(); F.Key(EKeys::SpaceBar, false); F.Key(EKeys::SpaceBar); F.Tick(0.2f);
 auto* Modal = F.UI->PushWidget(ERPGUILayer::System, UNarrativeQTEWidget::StaticClass(), FRPGUIOpenArgs(), true);
 F.Tick(); F.Tick(); const float Covered = F.Component->GetQTEView().ElapsedTime;
 for (int32 Frame = 0; Frame < 5; ++Frame) { F.Tick(0.2f); }
 TestTrue(TEXT("Modal pauses the attached source"), Source->IsPaused());
 TestEqual(TEXT("Covered time does not accumulate"), F.Component->GetQTEView().ElapsedTime, Covered);
 F.UI->RemoveWidget(ERPGUILayer::System, Modal); F.Tick(); F.Tick();
 TestTrue(TEXT("Only its owned modal pause resumes"), Source->IsPlaying());
 F.Key(EKeys::SpaceBar, true, true); F.Tick(0.2f);
 TestEqual(TEXT("Repeat cannot revive the hold"), F.QTEObserver->EndCount, 0);
 F.Key(EKeys::SpaceBar, false); F.Key(EKeys::SpaceBar);
 for (int32 Frame = 0; Frame < 12 && F.QTEObserver->EndCount == 0; ++Frame) { F.Tick(0.2f); }
 F.Tick(); TestEqual(TEXT("Fresh input completes after pause"), F.QTEObserver->LastResult, ENarrativeQTEResult::Success);
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQTEUntilSourceLoss, "IronicRPG.Narrative.QTE.EndModes.AttachedSourceLossCancels",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQTEUntilSourceLoss::RunTest(const FString&)
{
 for (int32 Case = 0; Case < 5; ++Case)
 {
  FSequenceWindowFixture F(false, Case != 0, Case == 0); F.Info->WindowMode = ENarrativeQTEWindowMode::UntilResolved;
  F.Enter();
  if (Case == 0) { F.Evaluate(1.2f); }
  if (Case == 1 || Case == 4) { if (Case == 4) { F.Key(EKeys::SpaceBar); } F.Source()->Stop(); }
  if (Case == 2) { F.Source()->PlayReverse(); }
  if (Case == 3) { F.Source()->SetPlayRate(0); }
  F.Tick(); F.Tick();
  TestEqual(TEXT("Lost source is cancellation, not Timeout or player failure"), F.QTEObserver->LastResult, ENarrativeQTEResult::Cancelled);
  TestEqual(TEXT("One cancelled result"), F.QTEObserver->EndCount, 1);
  TestEqual(TEXT("Source loss wins over queued input and never takes a gameplay branch"), F.Observer->LineCount, 0);
 }
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQTEUntilForeignSource, "IronicRPG.Narrative.QTE.EndModes.ForeignSequenceCannotResolve",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQTEUntilForeignSource::RunTest(const FString&)
{
 FSequenceWindowFixture F(false, true); F.Info->WindowMode = ENarrativeQTEWindowMode::UntilResolved; F.Enter();
 ALevelSequenceActor* Actor = nullptr;
 TStrongObjectPtr<ULevelSequencePlayer> Other(ULevelSequencePlayer::CreateLevelSequencePlayer(F.World, F.Asset.Get(),
  FMovieSceneSequencePlaybackSettings(), Actor));
 Other->Play(); Other->Update(3.f);
 if (auto Runner = Other->GetEvaluationTemplate().GetRunner()) { Runner->Flush(); }
 F.Tick(); TestEqual(TEXT("Another instance of the same asset cannot end the QTE"), F.QTEObserver->EndCount, 0);
 F.Key(EKeys::SpaceBar); F.Tick(); TestEqual(TEXT("Own source still accepts input"), F.QTEObserver->LastResult, ENarrativeQTEResult::Success);
 Other->Stop(); if (Actor) { Actor->Destroy(); }
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQTEUntilFailure, "IronicRPG.Narrative.QTE.EndModes.WrongInputAndExplicitStop",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQTEUntilFailure::RunTest(const FString&)
{
 for (bool Stop : { false, true })
 {
  FFixture F; auto* Info = CastChecked<UNarrativeQTENodeInfo>(F.Challenge(0.1f, ENarrativeQTEWrongInputPolicy::Fail)->NodeInfo);
  Info->WindowMode = ENarrativeQTEWindowMode::UntilResolved; F.Begin(); F.Tick();
  if (Stop) { F.Component->StopDialogue(); } else { F.Key(EKeys::F); }
  F.Tick(); F.Tick();
  TestEqual(TEXT("Original failure and cancellation contract"), F.QTEObserver->LastResult,
   Stop ? ENarrativeQTEResult::Cancelled : ENarrativeQTEResult::WrongInput);
  TestEqual(TEXT("One terminal event"), F.QTEObserver->EndCount, 1);
  TestEqual(TEXT("Only wrong input follows the failed branch"), F.Observer->LineCount, Stop ? 0 : 1);
 }
 return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQTEProgressImmediate, "IronicRPG.Narrative.QTE.Progress.InitialGainAndImmediateThreshold",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQTEProgressImmediate::RunTest(const FString&)
{
 FFixture F; auto* Info = CastChecked<UNarrativeQTENodeInfo>(F.Challenge()->NodeInfo);
 Info->Input.InputMode = ETaggedInputChallengeMode::Mash;
 Info->Input.Mash.InitialProgress = 0.2; Info->Input.Mash.GainPerPress = 0.2; Info->Input.Mash.SuccessThreshold = 0.75;
 F.Begin(); F.Tick(); TestTrue(TEXT("Initial score is exposed"), FMath::IsNearlyEqual(F.Component->GetQTEView().InputProgress.Progress, 0.2f));
 for (int32 Index = 0; Index < 3; ++Index) { F.Key(EKeys::SpaceBar); F.Key(EKeys::SpaceBar, false); }
 F.Tick(); TestEqual(TEXT("Custom threshold succeeds without filling to one"), F.QTEObserver->LastResult, ENarrativeQTEResult::Success);
 TestEqual(TEXT("Success branch"), F.Component->GetCurrentLine().DialogueText.ToString(), FString(TEXT("success")));
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQTEProgressDepletion, "IronicRPG.Narrative.QTE.Progress.DepletionBeforeInputAndBPResult",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQTEProgressDepletion::RunTest(const FString&)
{
 FFixture F; auto* Info = CastChecked<UNarrativeQTENodeInfo>(F.Challenge()->NodeInfo);
 Info->WindowMode = ENarrativeQTEWindowMode::UntilResolved; Info->Input.InputMode = ETaggedInputChallengeMode::Mash;
 auto& M = Info->Input.Mash; M.InitialProgress = 0.3; M.GainPerPress = 0.5;
 M.bEnableOpposition = true; M.DecayInterval = 0.1; M.DecayAmount = 0.2; M.bFailOnZero = true;
 Info->CallableBindingName = TEXT("TestQTEEvent"); F.Begin();
 TStrongObjectPtr<UNarrativeRuntimeTestDialogue> Session(Cast<UNarrativeRuntimeTestDialogue>(F.Component->GetActiveDialogue()));
 F.Tick(); F.World->Tick(LEVELTICK_TimeOnly, 0.21f); F.Key(EKeys::SpaceBar); F.Tick();
 TestEqual(TEXT("Already due decay wins over the late rescuing input"), F.QTEObserver->LastResult, ENarrativeQTEResult::Depleted);
 TestEqual(TEXT("One terminal result"), F.QTEObserver->EndCount, 1);
 TestEqual(TEXT("Depletion takes Failed"), F.Component->GetCurrentLine().DialogueText.ToString(), FString(TEXT("failed")));
 TestEqual(TEXT("One node notification"), Session->NodeEvents.Num(), 1);
 if (Session->NodeEvents.Num())
 { TestEqual(TEXT("BP bool false includes the distinct depleted reason"), Session->NodeEvents[0], FString(TEXT("QTE:0:5"))); }
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQTEProgressDelayed, "IronicRPG.Narrative.QTE.Progress.TimeLimitFinalSettlement",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQTEProgressDelayed::RunTest(const FString&)
{
 for (bool Passing : { false, true })
 {
  FFixture F; auto* Info = CastChecked<UNarrativeQTENodeInfo>(F.Challenge(0.6f)->NodeInfo);
  Info->Input.InputMode = ETaggedInputChallengeMode::Mash;
  auto& M = Info->Input.Mash; M.InitialProgress = 0.4; M.GainPerPress = 0.3; M.SuccessThreshold = 0.6;
  M.bSucceedOnThreshold = false;
  F.Begin(); F.Tick(); if (Passing) { F.Key(EKeys::SpaceBar); F.Key(EKeys::SpaceBar, false); }
  F.Tick(0.2f); TestEqual(TEXT("No early success even above target"), F.QTEObserver->EndCount, 0);
  for (int32 Frame = 0; Frame < 4; ++Frame) { F.Tick(0.2f); }
  TestEqual(TEXT("Deadline evaluates final value"), F.QTEObserver->LastResult,
   Passing ? ENarrativeQTEResult::Success : ENarrativeQTEResult::Timeout);
 }
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQTEProgressDeadlineHitch, "IronicRPG.Narrative.QTE.Progress.DeadlineClipsHitchBeforeDecaySettlement",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQTEProgressDeadlineHitch::RunTest(const FString&)
{
 for (bool Passing : { false, true })
 {
  FFixture F; auto* Info = CastChecked<UNarrativeQTENodeInfo>(F.Challenge(0.6f)->NodeInfo);
  Info->Input.InputMode = ETaggedInputChallengeMode::Mash;
  auto& M = Info->Input.Mash; M.InitialProgress = 1; M.SuccessThreshold = Passing ? 0.5 : 0.6; M.bSucceedOnThreshold = false;
  M.bEnableOpposition = true; M.DecayInterval = 0.2; M.DecayAmount = 0.15;
  F.World->GetWorldSettings()->MaxUndilatedFrameTime = 1.5f;
  F.Begin(); F.Tick(); F.Tick(0.8f); F.Tick();
  TestEqual(TEXT("Three decays by 0.6 seconds; no extra decay for the overshoot"), F.QTEObserver->LastResult,
   Passing ? ENarrativeQTEResult::Success : ENarrativeQTEResult::Timeout);
 }
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQTEProgressMarkFinal, "IronicRPG.Narrative.QTE.Progress.MarkAndNaturalEndSettlement",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQTEProgressMarkFinal::RunTest(const FString&)
{
 for (bool Natural : { false, true })
 {
  for (bool Decay : { false, true })
  {
   FSequenceWindowFixture F(false, false, Natural); F.Info->Input.InputMode = ETaggedInputChallengeMode::Mash;
   auto& M = F.Info->Input.Mash; M.InitialProgress = 0.8; M.SuccessThreshold = 0.7; M.bSucceedOnThreshold = false;
   M.bEnableOpposition = Decay; M.DecayInterval = 0.3; M.DecayAmount = 0.1;
   F.Enter(); TestEqual(TEXT("High initial value waits for the deadline"), F.QTEObserver->EndCount, 0);
   if (Natural) { F.Evaluate(1.2f); } else { F.Seek(36000); }
   F.Tick(); F.Tick();
   TestEqual(TEXT("Sequence endpoint evaluates after final decay"), F.QTEObserver->LastResult,
    Decay ? ENarrativeQTEResult::Timeout : ENarrativeQTEResult::Success);
   TestEqual(TEXT("One settlement including natural retirement"), F.QTEObserver->EndCount, 1);
  }
 }
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQTEProgressActivation, "IronicRPG.Narrative.QTE.Progress.InitialThresholdRequiresOpenWindow",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQTEProgressActivation::RunTest(const FString&)
{
 for (bool Hidden : { false, true })
 {
  FSequenceWindowFixture F(true); F.Info->Input.InputMode = ETaggedInputChallengeMode::Mash;
  F.Info->Input.Mash.InitialProgress = 0.9; F.Info->Input.Mash.SuccessThreshold = 0.8;
  if (Hidden) { F.UI->PushWidget(ERPGUILayer::System, UNarrativeQTEWidget::StaticClass(), FRPGUIOpenArgs(), true); }
  F.Enter(); TestEqual(TEXT("Initial target cannot resolve before Start"), F.QTEObserver->EndCount, 0);
  F.Seek(Hidden ? 36000 : 12000); F.Tick(); F.Tick();
  TestEqual(TEXT("Only a ready, opened window can succeed from its initial value"), F.QTEObserver->LastResult,
   Hidden ? ENarrativeQTEResult::Timeout : ENarrativeQTEResult::Success);
 }
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQTEProgressLoopPause, "IronicRPG.Narrative.QTE.Progress.LoopClockModalAndNonMutatingView",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQTEProgressLoopPause::RunTest(const FString&)
{
 FSequenceWindowFixture F(false, true); F.Info->WindowMode = ENarrativeQTEWindowMode::UntilResolved;
 F.Info->Input.InputMode = ETaggedInputChallengeMode::Mash;
 auto& M = F.Info->Input.Mash; M.InitialProgress = 0.6; M.GainPerPress = 0.1;
 M.bEnableOpposition = true; M.DecayInterval = 0.1; M.DecayAmount = 0.05; M.bFailOnZero = true;
 F.Enter(); const auto ID = F.Component->GetQTEView().RequestID;
 for (int32 Loop = 0; Loop < 2; ++Loop) { F.Evaluate(1.1f); F.Tick(0.1f); F.Tick(); }
 const auto View = F.Component->GetQTEView();
 TestTrue(TEXT("Loop retains request and surviving normalized progress"), View.RequestID == ID && View.InputProgress.Progress > 0.3f);
 TestTrue(TEXT("Large LS jumps do not become World-clock decay"), View.InputProgress.Progress < 0.6f);
 TestEqual(TEXT("Queries never consume another decay tick"), F.Component->GetQTEView().InputProgress.Progress, View.InputProgress.Progress);
 auto* Modal = F.UI->PushWidget(ERPGUILayer::System, UNarrativeQTEWidget::StaticClass(), FRPGUIOpenArgs(), true);
 F.Tick(); const float Covered = F.Component->GetQTEView().InputProgress.Progress;
 for (int32 Frame = 0; Frame < 5; ++Frame) { F.Tick(0.2f); }
 TestEqual(TEXT("Covered time does not drain progress"), F.Component->GetQTEView().InputProgress.Progress, Covered);
 F.UI->RemoveWidget(ERPGUILayer::System, Modal); F.Tick(); F.Tick();
 F.Key(EKeys::SpaceBar); F.Key(EKeys::SpaceBar, false); F.Tick();
 TestTrue(TEXT("Fresh press still gains progress after resume"), F.Component->GetQTEView().InputProgress.Progress > Covered);
 TestEqual(TEXT("No accidental resolution"), F.QTEObserver->EndCount, 0);
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQTEProgressUntilValidation, "IronicRPG.Narrative.QTE.Progress.UntilResolvedRejectsDelayedSuccess",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQTEProgressUntilValidation::RunTest(const FString&)
{
 FFixture F; auto* Info = CastChecked<UNarrativeQTENodeInfo>(F.Challenge()->NodeInfo);
 Info->WindowMode = ENarrativeQTEWindowMode::UntilResolved; Info->Input.InputMode = ETaggedInputChallengeMode::Mash;
 Info->Input.Mash.bSucceedOnThreshold = false; FString Diagnostic;
 TestFalse(TEXT("A missing settlement endpoint is rejected"), Info->ValidateQTE(Diagnostic));
 TestTrue(TEXT("Diagnostic identifies the incompatible setting"), Diagnostic.Contains(TEXT("Succeed On Threshold")));
 F.Begin(); TestEqual(TEXT("Invalid request fails rather than waiting forever"), F.Observer->LastReason, ENarrativeEndReason::Failed);
 return true;
}
#endif
