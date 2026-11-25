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

#include "Tests/NarrativeUITestTypes.h"
#include "Narrative/NarrativeSequenceLibrary.h"
#include "RPGRootUILayout.h"
#include "Widgets/UIWidgetStack.h"
#include "Nodes/NarrativeShowUINodeInfo.h"
#include "Animation/WidgetAnimation.h"
#include "Animation/WidgetAnimationState.h"

namespace NarrativeUITests
{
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
            Component = NewObject<UNarrativeSystemComponent>(Controller);
			Controller->AddInstanceComponent(Component);
			Component->RegisterComponent();
			Observer->Component = Component;
			Component->OnLinePresented.AddDynamic(Observer.Get(), &UNarrativeRuntimeObserver::Line);
			Component->OnDialogueEnded.AddDynamic(Observer.Get(), &UNarrativeRuntimeObserver::Ended);
			GetMutableDefault<UNarrativeRuntimeTestDialogue>()->TestGraph = Graph.Get();
			Graph->EntryNode = Node(nullptr);
			World->InitializeActorsForPlay(FURL());
			World->SetBegunPlay(true);
			Controller->DispatchBeginPlay();
		}

		~FFixture()
		{
			auto* ManagedDefaults = GetMutableDefault<UNarrativeManagedDialogueTestWidget>();
			ManagedDefaults->OnBirth = {}; ManagedDefaults->OnInitialize = {}; ManagedDefaults->OnLine = {}; ManagedDefaults->OnEnd = {};
			Component->StopDialogue();
			GetMutableDefault<UNarrativeUITestWidget>()->OnStart = {};
			GetMutableDefault<UNarrativeUITestWidget>()->OnInit = {};
			GetMutableDefault<UNarrativeUITestWidget>()->OnConfirm = {};
			GetMutableDefault<UNarrativeRuntimeTestDialogue>()->OnNotification = {};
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


		UNarrativeShowUINodeInfo* Build()
		{
			auto* Info = NewObject<UNarrativeShowUINodeInfo>();
			Info->WidgetClass = UNarrativeUITestWidget::StaticClass();
			Info->CallableBindingName = TEXT("TestPresentationEvent");
			auto* PageNode = Node(Info);
			Graph->EntryNode->OutputPins[0]->Connection = PageNode->InputPin;
			auto* LineInfo = NewObject<UNarrativeDialogueNodeInfo>();
			LineInfo->DialogueLine.DialogueText = FText::FromString(TEXT("After UI"));
			PageNode->OutputPins[0]->Connection = Node(LineInfo)->InputPin;
			return Info;
		}
		bool Begin() { return Component->BeginDialogue(UNarrativeRuntimeTestDialogue::StaticClass()); }
		UNarrativeUITestWidget* Page() { return Cast<UNarrativeUITestWidget>(UI->GetTopWidget(ERPGUILayer::Modal)); }
		void Tick()
		{
			++GFrameCounter; // Advance a synthetic frame so activation cannot reuse the opening confirmation.
			World->Tick(LEVELTICK_TimeOnly, 0.01f);
			FTSTicker::GetCoreTicker().Tick(0.01f);
		}
	};
}
using namespace NarrativeUITests;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeUIConfirmationTest, "IronicRPG.Narrative.UI.ConfirmationAndExitSignal",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeUIConfirmationTest::RunTest(const FString&)
{
	FFixture F;
	auto* Info = F.Build();
	Info->ContextData = NewObject<UInputAction>();
	TestTrue(TEXT("Accepted"), F.Begin());
	auto* Page = F.Page();
	if (!TestNotNull(TEXT("Page pushed"), Page)) { return false; }
	TestEqual(TEXT("Waits for page"), F.Component->GetPlaybackState(), ENarrativePlaybackState::WaitingForUI);
	TestEqual(TEXT("Context forwarded"), Page->GetPresentationContext(), Info->ContextData.Get());
	TestEqual(TEXT("Starts once"), Page->Starts, 1);
	TestFalse(TEXT("Advance cannot skip page"), F.Component->AdvanceDialogue());
	Page->SetCanConfirm(true);
	TestFalse(TEXT("Opening frame cannot confirm"), Page->Confirm());
	Page->SetCanConfirm(false);
	F.Tick();
	TestFalse(TEXT("Animation lock blocks confirm"), Page->Confirm());
	GetMutableDefault<UNarrativeUITestWidget>()->OnConfirm = [](auto*) {}; // Exit animation is still pending.
	Page->SetCanConfirm(true);
	F.UI->Confirm(); F.UI->Confirm();
	TestEqual(TEXT("Only one confirm callback"), Page->Confirms, 1);
	F.Tick();
	TestEqual(TEXT("Still waiting for exit animation"), F.Observer->LineCount, 0);
	Page->CompletePresentation(); Page->CompletePresentation();
	F.Tick();
	TestEqual(TEXT("One next line"), F.Observer->LineCount, 1);
	TestNull(TEXT("Only owned page removed"), F.UI->GetTopWidget(ERPGUILayer::Modal));
	TestFalse(TEXT("Stale page cannot confirm"), Page->Confirm());
	Page->CompletePresentation(); F.Tick();
	TestEqual(TEXT("Stale completion does not advance"), F.Observer->LineCount, 1);
	const auto* Dialogue = CastChecked<UNarrativeRuntimeTestDialogue>(F.Component->GetActiveDialogue());
	TestEqual(TEXT("Typed completion notification"), Dialogue->NodeEvents.Num(), 1);
	TestEqual(TEXT("Normal result"), Dialogue->NodeEvents[0], FString(TEXT("UI:0")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeUIOverlayTest, "IronicRPG.Narrative.UI.ModalOverlayPreservesAnimationAndPendingCompletion",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeUIOverlayTest::RunTest(const FString&)
{
	FFixture F; F.Build(); F.Begin();
	auto* Page = F.Page(); if (!Page) { return false; }
	Page->PlayAnimation(Page->Animation); Page->FlushAnimations(); F.Tick();
	const auto State = Page->GetTestAnimationState();
	if (!TestTrue(TEXT("Animation state exists"), State.IsValid())) { return false; }
	auto* Cover = F.UI->PushWidget(ERPGUILayer::System, UNarrativeRuntimeDefaultWidget::StaticClass(), FRPGUIOpenArgs());
	F.Tick();
	TestEqual(TEXT("Overlay pauses running animation"), State->GetPlaybackStatus(), EMovieScenePlayerStatus::Paused);
	Page->SetCanConfirm(true);
	TestFalse(TEXT("Covered page cannot confirm"), Page->Confirm());
	F.UI->RemoveWidget(ERPGUILayer::System, Cover); F.Tick();
	TestEqual(TEXT("Restoring resumes the same animation"), State->GetPlaybackStatus(), EMovieScenePlayerStatus::Playing);
	TestEqual(TEXT("Restoring does not restart presentation"), Page->Starts, 1);
	Cover = F.UI->PushWidget(ERPGUILayer::System, UNarrativeRuntimeDefaultWidget::StaticClass(), FRPGUIOpenArgs());
	F.Tick();
	Page->CompletePresentation(); F.Tick();
	TestEqual(TEXT("Covered completion waits"), F.Observer->LineCount, 0);
	F.UI->RemoveWidget(ERPGUILayer::System, Cover); F.Tick();
	TestEqual(TEXT("Restored completion advances once"), F.Observer->LineCount, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeUIFreeMovementTest, "IronicRPG.Narrative.UI.FreeMovementScopedInputAndAutoWait",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeUIFreeMovementTest::RunTest(const FString&)
{
	FFixture F;
	auto* SetMode = NewObject<UNarrativeInteractionModeNodeInfo>();
	SetMode->InteractionMode = EDialogueInteractionMode::FreeMovement;
	F.Build();
	auto* First = F.Graph->EntryNode->OutputPins[0]->Connection;
	auto* ModeNode = F.Node(SetMode); F.Graph->EntryNode->OutputPins[0]->Connection = ModeNode->InputPin;
	ModeNode->OutputPins[0]->Connection = First;
	F.Begin(); F.Tick();
	TestEqual(TEXT("Interaction mode retained"), F.Component->GetInteractionMode(), EDialogueInteractionMode::FreeMovement);
	TestEqual(TEXT("UI control acquired"), F.Controller->GetControlMode(), ERPGControlMode::UI);
	TestEqual(TEXT("Auto cannot skip UI"), F.Observer->LineCount, 0);
	F.Page()->CompletePresentation(); F.Tick();
	TestEqual(TEXT("Original gameplay control restored"), F.Controller->GetControlMode(), ERPGControlMode::Gameplay);
	TestEqual(TEXT("Free mode retained after page"), F.Component->GetInteractionMode(), EDialogueInteractionMode::FreeMovement);
	TestEqual(TEXT("Next line shown"), F.Observer->LineCount, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeUICancelTest, "IronicRPG.Narrative.UI.CancelPolicyAndExternalRemoval",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeUICancelTest::RunTest(const FString&)
{
	for (int32 Kind = 0; Kind < 4; ++Kind)
	{
		FFixture F; auto* Info = F.Build(); Info->bAllowCancel = Kind == 1;
		F.Begin(); F.Tick();
		auto* Page = F.Page(); if (!Page) { return false; }
		if (Kind <= 1) { F.UI->Cancel(); }
		else if (Kind == 2) { F.UI->RemoveWidget(ERPGUILayer::Modal, Page); }
		else { F.UI->GetRootLayout()->RemoveFromParent(); }
		F.Tick();
		if (Kind == 0)
		{ TestTrue(TEXT("Cancel disabled by default"), F.Component->IsDialogueActive()); continue; }
		TestEqual(TEXT("Cancelled once"), F.Observer->EndCount, 1);
		TestEqual(TEXT("Never normal completion"), F.Observer->LastReason, ENarrativeEndReason::Cancelled);
		TestEqual(TEXT("No following line"), F.Observer->LineCount, 0);
		TestEqual(TEXT("Gameplay restored"), F.Controller->GetControlMode(), ERPGControlMode::Gameplay);
		Page->CompletePresentation(); F.Tick();
		TestEqual(TEXT("Stale result ignored"), F.Observer->EndCount, 1);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeUIReentryTest, "IronicRPG.Narrative.UI.SynchronousStartCompletionAndCancellation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeUIReentryTest::RunTest(const FString&)
{
	for (int32 Kind = 0; Kind < 3; ++Kind)
	{
		FFixture F; F.Build();
		auto Stop = [&F](auto*) { F.Component->StopDialogue(); CollectGarbage(RF_NoFlags); };
		if (Kind == 0) { GetMutableDefault<UNarrativeUITestWidget>()->OnStart = [](auto* Page) { Page->CompletePresentation(); }; }
		if (Kind == 1) { GetMutableDefault<UNarrativeUITestWidget>()->OnStart = Stop; }
		if (Kind == 2) { GetMutableDefault<UNarrativeUITestWidget>()->OnInit = Stop; }
		F.Begin(); F.Tick();
		TestNull(TEXT("No leaked page"), F.UI->GetTopWidget(ERPGUILayer::Modal));
		TestEqual(TEXT("Only completed case advances"), F.Observer->LineCount, Kind == 0 ? 1 : 0);
		if (Kind != 0) { TestEqual(TEXT("Cancelled"), F.Observer->LastReason, ENarrativeEndReason::Cancelled); }
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeUIStopTest, "IronicRPG.Narrative.UI.StopNotificationAndNewSessionIsolation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeUIStopTest::RunTest(const FString&)
{
	FFixture F; F.Build(); F.Begin(); F.Tick();
	TStrongObjectPtr<UNarrativeUITestWidget> Old(F.Page());
	int32 Notifications = 0;
	GetMutableDefault<UNarrativeRuntimeTestDialogue>()->OnNotification = [&](auto* Dialogue, FName Name)
	{
		if (Name == TEXT("UI"))
		{
			++Notifications;
			TestEqual(TEXT("Cancelled notification"), Dialogue->NodeEvents.Last(), FString(TEXT("UI:1")));
		}
	};
	F.Component->StopDialogue();
	TestEqual(TEXT("Stop notifies once"), Notifications, 1);
	GetMutableDefault<UNarrativeRuntimeTestDialogue>()->OnNotification = {};
	F.Begin(); F.Tick();
	auto* Current = F.Page();
	Old->CompletePresentation(); F.Tick();
	TestEqual(TEXT("Old widget cannot remove new page"), F.Page(), Current);
	TestEqual(TEXT("Old widget cannot advance new session"), F.Observer->LineCount, 0);
	Current->CompletePresentation(); F.Tick();
	TestEqual(TEXT("New session completes independently"), F.Observer->LineCount, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeUIInvalidTest, "IronicRPG.Narrative.UI.InvalidConfigurationFailsAndDisabledBypasses",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeUIInvalidTest::RunTest(const FString&)
{
	for (int32 Kind = 0; Kind < 3; ++Kind)
	{
		FFixture F; auto* Info = F.Build(); Info->WidgetClass = nullptr;
		Info->bEnabledInEditor = Kind == 2;
		if (Kind == 0) { Info->bEnabledInEditor = true; }
		if (Kind == 1) { Info->bEnabledInEditor = false; }
		if (Kind == 2) { Info->WidgetClass = UNarrativeUITestWidget::StaticClass(); Info->Layer = ERPGUILayer::Num; }
		F.Begin(); F.Tick();
		TestEqual(TEXT("Only disabled node bypasses"), F.Observer->LineCount, Kind == 1 ? 1 : 0);
		if (Kind != 1) { TestEqual(TEXT("Invalid configuration fails"), F.Observer->LastReason, ENarrativeEndReason::Failed); }
		TestNull(TEXT("No page remains"), F.UI->GetTopWidget(ERPGUILayer::Modal));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeUINotificationReentryTest, "IronicRPG.Narrative.UI.NotificationReentryDoesNotAdvance",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeUINotificationReentryTest::RunTest(const FString&)
{
	FFixture F; F.Build(); F.Begin(); F.Tick();
	GetMutableDefault<UNarrativeRuntimeTestDialogue>()->OnNotification = [&F](auto*, FName)
	{ F.Component->StopDialogue(); CollectGarbage(RF_NoFlags); };
	F.Page()->CompletePresentation(); F.Tick();
	TestEqual(TEXT("One cancellation"), F.Observer->EndCount, 1);
	TestEqual(TEXT("No stale Graph continuation"), F.Observer->LineCount, 0);
	TestNull(TEXT("Page cleaned before notification"), F.UI->GetTopWidget(ERPGUILayer::Modal));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeUIControlLossTest, "IronicRPG.Narrative.UI.ControlTakeoverOverridesQueuedCompletion",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeUIControlLossTest::RunTest(const FString&)
{
	FFixture F; F.Build(); F.Begin(); F.Tick();
	F.Page()->CompletePresentation();
	F.Controller->SetControlMode(ERPGControlMode::Mixed); F.Tick();
	TestEqual(TEXT("Cancelled on external mode takeover"), F.Observer->LastReason, ENarrativeEndReason::Cancelled);
	TestEqual(TEXT("Queued success cannot advance"), F.Observer->LineCount, 0);
	TestEqual(TEXT("New control mode retained"), F.Controller->GetControlMode(), ERPGControlMode::Mixed);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeUIEndPlayTest, "IronicRPG.Narrative.UI.EndPlayCleansPageWithoutNodeNotification",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeUIEndPlayTest::RunTest(const FString&)
{
	FFixture F; F.Build(); F.Begin(); F.Tick();
	int32 Notices = 0;
	GetMutableDefault<UNarrativeRuntimeTestDialogue>()->OnNotification = [&](auto*, FName) { ++Notices; };
	F.Component->DestroyComponent(); F.Tick();
	TestNull(TEXT("Page removed"), F.UI->GetTopWidget(ERPGUILayer::Modal));
	TestEqual(TEXT("No business callback during EndPlay"), Notices, 0);
	TestEqual(TEXT("Control restored"), F.Controller->GetControlMode(), ERPGControlMode::Gameplay);
	return true;
}

namespace NarrativeUITests
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(SpecialDialogue, "Narrative.Test.Managed.Special");
	UNarrativeRuntimeNode* AddManagedLine(FFixture& F, const TCHAR* Text)
	{
		auto* Info = NewObject<UNarrativeDialogueNodeInfo>(); Info->DialogueLine.DialogueText = FText::FromString(Text);
		Info->SpeakerName = FText::FromString(TEXT("Atom"));
		return F.Node(Info);
	}
	void ConfigureManaged(FFixture& F)
	{ F.Component->DefaultDialogueWidgetClass = UNarrativeManagedDialogueTestWidget::StaticClass(); }
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeManagedDialogueLifecycleTest, "IronicRPG.Narrative.UI.Automatic.LineOptionsAndLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeManagedDialogueLifecycleTest::RunTest(const FString&)
{
	FFixture F; ConfigureManaged(F);
	auto* First = AddManagedLine(F, TEXT("First")); auto* Second = AddManagedLine(F, TEXT("Second"));
	F.Graph->EntryNode->OutputPins[0]->Connection = First->InputPin; First->OutputPins[0]->Connection = Second->InputPin;
	auto* Choices = NewObject<UNarrativePlayerOptionsNodeInfo>(); Choices->Options.AddDefaulted(2);
	Choices->Options[0].DialogueLine.DialogueText = FText::FromString(TEXT("Yes"));
	Choices->Options[1].DialogueLine.DialogueText = FText::FromString(TEXT("No"));
	auto* ChoiceNode = F.Node(Choices); ChoiceNode->OutputPins[0]->OptionGuid = Choices->Options[0].OptionGuid;
	auto* Extra = NewObject<UNarrativeRuntimePin>(ChoiceNode); Extra->Parent = ChoiceNode; Extra->OptionGuid = Choices->Options[1].OptionGuid;
	ChoiceNode->OutputPins.Add(Extra); Second->OutputPins[0]->Connection = ChoiceNode->InputPin;
	ChoiceNode->OutputPins[0]->Connection = AddManagedLine(F, TEXT("Chosen"))->InputPin;
	bool bUIBeforeObserver = false;
	F.Observer->OnLine = [&]()
	{
		auto* Page = Cast<UNarrativeManagedDialogueTestWidget>(F.Component->GetDialogueWidget());
		bUIBeforeObserver = Page && Page->CurrentLine.DialogueText.EqualTo(F.Component->GetCurrentLine().DialogueText);
	};
	TestTrue(TEXT("Begin automatically presents UI"), F.Begin());
	TStrongObjectPtr<UNarrativeManagedDialogueTestWidget> Page(Cast<UNarrativeManagedDialogueTestWidget>(F.Component->GetDialogueWidget()));
	if (!TestNotNull(TEXT("Managed focused page"), Page.Get())) { return false; }
	TestTrue(TEXT("UI is updated before the BP observation event"), bUIBeforeObserver);
	TestEqual(TEXT("UIFramework owns the focused page"), F.UI->GetTopWidget(ERPGUILayer::Modal), static_cast<UWidgetBase*>(Page.Get()));
	TestEqual(TEXT("Component passed through interface"), Page->Component.Get(), F.Component);
	TestEqual(TEXT("Speaker passed through interface"), Page->Speaker.ToString(), FString(TEXT("Atom")));
	FRPGUIOpenArgs CoverArgs;
	auto* Cover = F.UI->PushWidget(ERPGUILayer::Modal, UNarrativeUITestWidget::StaticClass(), CoverArgs);
	F.Component->AdvanceDialogue();
	TestEqual(TEXT("Updates preserve stack-owned hiding"), Page->GetVisibility(), ESlateVisibility::Hidden);
	F.UI->RemoveWidget(ERPGUILayer::Modal, Cover);
	TestEqual(TEXT("The stack restores the updated page"), Page->GetVisibility(), ESlateVisibility::Visible);
	TestEqual(TEXT("Same class reuses the page"), F.Component->GetDialogueWidget(), static_cast<UUserWidget*>(Page.Get()));
	TestEqual(TEXT("Initialized only once"), Page->Initializations, 1);
	TestEqual(TEXT("Second line received"), Page->Lines, 2);
	F.Component->AdvanceDialogue();
	TestEqual(TEXT("Options use the same page"), F.Component->GetDialogueWidget(), static_cast<UUserWidget*>(Page.Get()));
	TestEqual(TEXT("All options delivered"), Page->Options.Num(), 2);
	TestEqual(TEXT("Option identity delivered"), Page->Options[0].OptionGuid, Choices->Options[0].OptionGuid);
	TestTrue(TEXT("Option selection remains a Component operation"), F.Component->SelectOption(Choices->Options[0].OptionGuid));
	TestEqual(TEXT("Choice advances to expected line"), Page->CurrentLine.DialogueText.ToString(), FString(TEXT("Chosen")));
	TestTrue(TEXT("Old choices are cleared"), Page->Options.IsEmpty());
	auto* Other = F.UI->PushWidget(ERPGUILayer::System, UNarrativeRuntimeDefaultWidget::StaticClass(), FRPGUIOpenArgs());
	F.Component->AdvanceDialogue();
	TestNull(TEXT("Normal completion clears managed reference"), F.Component->GetDialogueWidget());
	TestEqual(TEXT("Normal end delivered once"), Page->Ends, 1);
	TestEqual(TEXT("Normal reason delivered"), Page->LastReason, ENarrativeEndReason::Completed);
	TestNull(TEXT("Own page detached"), Page->GetParent());
	TestEqual(TEXT("An unrelated UI page is preserved"), F.UI->GetTopWidget(ERPGUILayer::System), Other);
	F.Observer->OnLine = nullptr;
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeManagedDialogueTagTest, "IronicRPG.Narrative.UI.Automatic.TagReplacementAndMissingConfiguration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeManagedDialogueTagTest::RunTest(const FString&)
{
	FFixture F; ConfigureManaged(F);
	auto* First = AddManagedLine(F, TEXT("Default")); auto* Second = AddManagedLine(F, TEXT("Special"));
	CastChecked<UNarrativeDialogueNodeInfo>(Second->NodeInfo)->PresentationTag = SpecialDialogue;
	F.Component->DialogueWidgetClassOverrides.Add(SpecialDialogue, UNarrativeSpecialDialogueTestWidget::StaticClass());
	F.Graph->EntryNode->OutputPins[0]->Connection = First->InputPin; First->OutputPins[0]->Connection = Second->InputPin;
	F.Begin();
	TStrongObjectPtr<UNarrativeManagedDialogueTestWidget> Previous(Cast<UNarrativeManagedDialogueTestWidget>(F.Component->GetDialogueWidget()));
	F.Component->AdvanceDialogue();
	TestTrue(TEXT("Tag selects the specialized class"), F.Component->GetDialogueWidget()->IsA<UNarrativeSpecialDialogueTestWidget>());
	TestEqual(TEXT("Outgoing UI is ended once"), Previous->Ends, 1);
	TestNull(TEXT("Outgoing UI removed"), Previous->GetParent());
	F.Component->StopDialogue(); F.Component->StopDialogue();
	F.Component->DefaultDialogueWidgetClass = nullptr; F.Component->DialogueWidgetClassOverrides.Reset();
	TestTrue(TEXT("No configured UI does not block playback"), F.Begin());
	TestNull(TEXT("No fallback page is invented"), F.Component->GetDialogueWidget());
	TestFalse(TEXT("Missing UI has a diagnostic"), F.Component->DialogueWidgetDiagnostic.IsEmpty());
	F.Component->StopDialogue(); F.Component->DefaultDialogueWidgetClass = UNarrativeRuntimeDefaultWidget::StaticClass();
	TestTrue(TEXT("Legacy widget without interface does not terminate playback"), F.Begin());
	TestTrue(TEXT("Unsupported UI is diagnosed"), F.Component->DialogueWidgetDiagnostic.Contains(TEXT("DialogueWidgetInterface")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeManagedDialogueModesTest, "IronicRPG.Narrative.UI.Automatic.ModeSwitchAndPresentationTokens",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeManagedDialogueModesTest::RunTest(const FString&)
{
	FFixture F; ConfigureManaged(F);
	F.Component->DefaultFreeMovementDialogueWidgetClass = UNarrativePassiveDialogueTestWidget::StaticClass();
	auto* First = AddManagedLine(F, TEXT("Keep this line"));
	CastChecked<UNarrativeDialogueNodeInfo>(First->NodeInfo)->DialogueLine.AutoAdvanceDuration = 0.1f;
	F.Graph->EntryNode->OutputPins[0]->Connection = First->InputPin;
	F.Begin(); TStrongObjectPtr<UUserWidget> Original(F.Component->GetDialogueWidget());
	const int64 OriginalToken = F.Component->GetLinePresentationToken();
	F.Component->SetInteractionMode(EDialogueInteractionMode::FreeMovement);
	auto* Passive = Cast<UNarrativePassiveDialogueTestWidget>(F.Component->GetDialogueWidget());
	if (!TestNotNull(TEXT("Passive widget automatically created"), Passive)) { return false; }
	TestTrue(TEXT("Passive widget is attached to its player's screen"), Passive->IsInViewport());
	TestEqual(TEXT("Passive UI cannot intercept pointer input"), Passive->GetVisibility(), ESlateVisibility::HitTestInvisible);
	TestEqual(TEXT("Current line is restored"), Passive->CurrentLine.DialogueText.ToString(), FString(TEXT("Keep this line")));
	TestNull(TEXT("Focused page detached"), Original->GetParent());
	TestEqual(TEXT("FreeMovement restores gameplay control"), F.Controller->GetControlMode(), ERPGControlMode::Gameplay);
	F.Component->SetInteractionMode(EDialogueInteractionMode::Focused);
	auto* Focused = Cast<UNarrativeManagedDialogueTestWidget>(F.Component->GetDialogueWidget());
	if (!TestNotNull(TEXT("Focused widget restored"), Focused)) { return false; }
	TestTrue(TEXT("Restoration is explicitly marked"), Focused->bWasRefresh);
	TestEqual(TEXT("Mode switching does not rebroadcast the line event"), F.Observer->LineCount, 1);
	const int64 CurrentToken = F.Component->GetLinePresentationToken();
	TestTrue(TEXT("Outgoing UI async work is invalidated"), OriginalToken != CurrentToken);
	F.Component->BeginLinePresentation(CurrentToken, true, false);
	F.Component->SetAdvanceMode(EDialogueAdvanceMode::Auto);
	F.Component->ReportLineTextCompleted(OriginalToken);
	for (int32 Index = 0; Index < 20; ++Index) { ++GFrameCounter; F.World->Tick(LEVELTICK_All, 0.1f); }
	TestTrue(TEXT("An old UI completion cannot release the new text wait"), F.Component->IsDialogueActive());
	F.Component->ReportLineTextCompleted(CurrentToken);
	for (int32 Index = 0; Index < 10 && F.Component->IsDialogueActive(); ++Index) { ++GFrameCounter; F.World->Tick(LEVELTICK_All, 0.1f); }
	TestFalse(TEXT("Current UI completion lets Auto continue"), F.Component->IsDialogueActive());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeManagedDialogueReentryTest, "IronicRPG.Narrative.UI.Automatic.CancellationAndCallbackGC",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeManagedDialogueReentryTest::RunTest(const FString&)
{
	for (int32 Stage = 0; Stage < 3; ++Stage)
	{
		FFixture F; ConfigureManaged(F);
		F.Graph->EntryNode->OutputPins[0]->Connection = AddManagedLine(F, TEXT("Cancel"))->InputPin;
		auto* Defaults = GetMutableDefault<UNarrativeManagedDialogueTestWidget>();
		auto Stop = [&](UNarrativeManagedDialogueTestWidget*) { F.Component->StopDialogue(); CollectGarbage(RF_NoFlags); };
		if (Stage == 0) { Defaults->OnBirth = Stop; }
		else if (Stage == 1) { Defaults->OnInitialize = Stop; }
		else { Defaults->OnLine = Stop; }
		TestTrue(TEXT("Playback accepted before callback cancellation"), F.Begin());
		TestFalse(TEXT("Callback cancellation settles playback"), F.Component->IsDialogueActive());
		TestNull(TEXT("No stale managed reference"), F.Component->GetDialogueWidget());
		TestTrue(TEXT("No orphan page in the modal stack"), F.UI->GetRootLayout()->GetModalStack()->IsEmpty());
		if (auto* Created = Defaults->LastCreated.Get())
		{ TestEqual(TEXT("Each created UI is ended once"), Created->Ends, 1); TestNull(TEXT("Created UI is detached"), Created->GetParent()); }
		TestEqual(TEXT("Cancelled creation does not publish stale presentation events"), F.Observer->LineCount, 0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeManagedDialogueFailureTest, "IronicRPG.Narrative.UI.Automatic.FailureOwnerEndAndShowUI",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeManagedDialogueFailureTest::RunTest(const FString&)
{
	{
		FFixture F; ConfigureManaged(F);
		auto* First = AddManagedLine(F, TEXT("Before failure"));
		auto* Bad = NewObject<UNarrativeSetVariablesNodeInfo>(); FNarrativeVariableAssignment Assignment;
		Assignment.VariableName = TEXT("MissingManagedVariable"); Assignment.Value.AddProperty(TEXT("Value"), EPropertyBagPropertyType::Int32);
		Bad->VariableAssignments.Add(Assignment);
		F.Graph->EntryNode->OutputPins[0]->Connection = First->InputPin; First->OutputPins[0]->Connection = F.Node(Bad)->InputPin;
		F.Begin(); TStrongObjectPtr<UNarrativeManagedDialogueTestWidget> Page(Cast<UNarrativeManagedDialogueTestWidget>(F.Component->GetDialogueWidget()));
		F.Component->AdvanceDialogue();
		TestEqual(TEXT("Failure reaches UI cleanup"), Page->LastReason, ENarrativeEndReason::Failed);
		TestEqual(TEXT("Failure ends UI once"), Page->Ends, 1); TestNull(TEXT("Failure removes UI"), Page->GetParent());
	}
	{
		FFixture F; ConfigureManaged(F); F.Build()->Layer = ERPGUILayer::Menu;
		auto* ShowNode = F.Graph->EntryNode->OutputPins[0]->Connection->Parent;
		auto* First = AddManagedLine(F, TEXT("Before special UI"));
		F.Graph->EntryNode->OutputPins[0]->Connection = First->InputPin; First->OutputPins[0]->Connection = ShowNode->InputPin;
		F.Begin(); TStrongObjectPtr<UUserWidget> Page(F.Component->GetDialogueWidget());
		F.Component->AdvanceDialogue(); F.Tick();
		auto* Special = Cast<UNarrativeUITestWidget>(F.UI->GetTopWidget(ERPGUILayer::Menu));
		if (!TestNotNull(TEXT("Show UI still owns its independent page"), Special)) { return false; }
		TestNull(TEXT("No empty modal dialogue page blocks lower-layer Show UI"), F.Component->GetDialogueWidget());
		TestNull(TEXT("Old dialogue page detached during Show UI"), Page->GetParent());
		Special->CompletePresentation(); F.Tick();
		TestNotNull(TEXT("Dialogue UI is recreated after Show UI"), F.Component->GetDialogueWidget());
		TestEqual(TEXT("Graph actually resumes after Show UI"), F.Component->GetCurrentLine().DialogueText.ToString(), FString(TEXT("After UI")));
		F.Component->DestroyComponent();
		TestNull(TEXT("Owner end releases the dialogue UI"), F.Component->GetDialogueWidget());
		TestNull(TEXT("Owner end detaches the dialogue page"), Page->GetParent());
	}
	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeManagedDialogueTemporaryFocusTest, "IronicRPG.Narrative.UI.Automatic.OptionsTemporarilyFocusFreeMovement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeManagedDialogueTemporaryFocusTest::RunTest(const FString&)
{
	FFixture F; ConfigureManaged(F);
	auto* Defaults = GetMutableDefault<UNarrativeRuntimeTestDialogue>();
	TGuardValue<EDialogueInteractionMode> Mode(Defaults->DefaultInteractionMode, EDialogueInteractionMode::FreeMovement);
	F.Component->DefaultFreeMovementDialogueWidgetClass = UNarrativePassiveDialogueTestWidget::StaticClass();
	auto* First = AddManagedLine(F, TEXT("Walk"));
	auto* Options = NewObject<UNarrativePlayerOptionsNodeInfo>(); Options->Options.AddDefaulted();
	Options->Options[0].DialogueLine.DialogueText = FText::FromString(TEXT("Answer"));
	auto* ChoiceNode = F.Node(Options); ChoiceNode->OutputPins[0]->OptionGuid = Options->Options[0].OptionGuid;
	F.Graph->EntryNode->OutputPins[0]->Connection = First->InputPin; First->OutputPins[0]->Connection = ChoiceNode->InputPin;
	ChoiceNode->OutputPins[0]->Connection = AddManagedLine(F, TEXT("Walk again"))->InputPin;
	F.Begin(); TestTrue(TEXT("Initial UI is passive"), F.Component->GetDialogueWidget()->IsA<UNarrativePassiveDialogueTestWidget>());
	F.Component->AdvanceDialogue();
	auto* Focused = Cast<UNarrativeManagedDialogueTestWidget>(F.Component->GetDialogueWidget());
	if (!TestNotNull(TEXT("Options get a focused page"), Focused)) { return false; }
	TestEqual(TEXT("Options temporarily acquire UI control"), F.Controller->GetControlMode(), ERPGControlMode::UI);
	F.Component->SelectOption(Options->Options[0].OptionGuid);
	TestTrue(TEXT("Selection restores the passive UI"), F.Component->GetDialogueWidget()->IsA<UNarrativePassiveDialogueTestWidget>());
	TestEqual(TEXT("Selection restores gameplay control"), F.Controller->GetControlMode(), ERPGControlMode::Gameplay);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FNarrativeManagedDialogueSubtitleTest, "IronicRPG.Narrative.UI.Automatic.SequenceSubtitlePresentation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FNarrativeManagedDialogueSubtitleTest::RunTest(const FString&)
{
	FFixture F; ConfigureManaged(F);
	auto* Info = NewObject<UNarrativeCutsceneNodeInfo>();
	Info->Cutscene = NewObject<ULevelSequence>(Info); Info->Cutscene->Initialize();
	Info->Cutscene->GetMovieScene()->SetPlaybackRange(0, 240);
	F.Graph->EntryNode->OutputPins[0]->Connection = F.Node(Info)->InputPin;
	F.Begin();
	TestNull(TEXT("A sequence without subtitles does not create an empty page"), F.Component->GetDialogueWidget());
	FDialogueSequenceSubtitle Subtitle; Subtitle.Text = FText::FromString(TEXT("Sequence subtitle"));
	Subtitle.SpeakerName = FText::FromString(TEXT("Narrator"));
	TestTrue(TEXT("Sequence accepts its subtitle"), UNarrativeSequenceLibrary::ShowDialogueSubtitle(F.Component->GetActiveSequencePlayer(), Subtitle));
	TStrongObjectPtr<UNarrativeManagedDialogueTestWidget> Page(Cast<UNarrativeManagedDialogueTestWidget>(F.Component->GetDialogueWidget()));
	if (!TestNotNull(TEXT("Sequence subtitles use the managed interface"), Page.Get())) { return false; }
	TestEqual(TEXT("Sequence text delivered"), Page->CurrentLine.DialogueText.ToString(), Subtitle.Text.ToString());
	TestEqual(TEXT("Sequence speaker delivered"), Page->Speaker.ToString(), Subtitle.SpeakerName.ToString());
	TestTrue(TEXT("Subtitle clear accepted"), UNarrativeSequenceLibrary::ClearDialogueSubtitle(F.Component->GetActiveSequencePlayer()));
	TestTrue(TEXT("Subtitle text cleared"), Page->CurrentLine.DialogueText.IsEmpty());
	TestEqual(TEXT("Empty page is collapsed"), Page->GetVisibility(), ESlateVisibility::Collapsed);
	F.Component->StopDialogue(); TestEqual(TEXT("Sequence stop cleans UI once"), Page->Ends, 1);
	return true;
}

#endif
