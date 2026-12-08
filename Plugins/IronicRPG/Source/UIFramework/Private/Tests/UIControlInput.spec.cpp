// Copyright Ironic Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Misc/AutomationTest.h"
#include "Misc/ScopedCVar.h"
#include "Animation/WidgetAnimation.h"
#include "Characters/CharacterControlComponent.h"
#include "Abilities/RPGAbilitySystemComponent.h"
#include "Components/Button.h"
#include "Components/OverlaySlot.h"
#include "Components/UIControlComponent.h"
#include "EnhancedInputComponent.h"
#include "EnhancedPlayerInput.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Application/SlateUser.h"
#include "GameFramework/Pawn.h"
#include "InputAction.h"
#include "InputKeyEventArgs.h"
#include "InputMappingContext.h"
#include "InputTriggers.h"
#include "Misc/ScopeExit.h"
#include "Rendering/DrawElements.h"
#include "RPGRootUILayout.h"
#include "Slate/SceneViewport.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/MenuBase.h"
#include "Widgets/Contents/InteractiveWidget.h"
#include "Widgets/GridWidget.h"
#include "Widgets/SViewport.h"
#include "Widgets/SWindow.h"
#include "Widgets/UIWidgetStack.h"

namespace UIControlInputTests
{
    struct FFixture
    {
    public:
        TUniquePtr<FScopedCVar<int32>> CommonUICompatibilityCheck;
        TStrongObjectPtr<UGameInstance> Game{ NewObject<UGameInstance>(GEngine) };
        TStrongObjectPtr<UGameViewportClient> Viewport{ NewObject<UGameViewportClient>(GEngine) };
        TStrongObjectPtr<ULocalPlayer> Player{ NewObject<ULocalPlayer>(GEngine) };
        TSharedPtr<SViewport> Widget;
        TSharedPtr<FSceneViewport> SceneViewport;
        UWorld* World = nullptr;
        ARPGPlayerController* Controller = nullptr;
        UUIControlComponent* UI = nullptr;
        UInputMappingContext* UIContext = nullptr;

    public:
        FFixture()
        {
            // This component does not route through CommonUI; the fixture intentionally uses the engine viewport.
            if (IConsoleManager::Get().FindConsoleVariable(TEXT("CommonUI.Debug.CheckGameViewportClientValid")))
            {
                CommonUICompatibilityCheck = MakeUnique<FScopedCVar<int32>>(TEXT("CommonUI.Debug.CheckGameViewportClientValid"), 0);
            }
            Game->InitializeStandalone(FName(*FGuid::NewGuid().ToString()));
            World = Game->GetWorld();
            FWorldContext& Context = GEngine->GetWorldContextFromWorldChecked(World);
            Context.GameViewport = Viewport.Get();
            Viewport->Init(Context, Game.Get(), false);
            Widget = SNew(SViewport);
            SceneViewport = FSceneViewport::Create(TStrongPtrVariant<FViewportClient>(Viewport.Get()), Widget);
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
            // The routing policy must work even when no visual root or HUD has been configured.
            FindFProperty<FBoolProperty>(UI->GetClass(), TEXT("bAutoInitializeRootLayout"))->SetPropertyValue_InContainer(UI, false);
            UIContext = NewObject<UInputMappingContext>(UI);
            FindFProperty<FObjectProperty>(UI->GetClass(), TEXT("InputMappingContext"))->SetObjectPropertyValue_InContainer(UI, UIContext);
            World->InitializeActorsForPlay(FURL());

            SeedUI();
        }

        void SeedUI()
        {
            Controller->SetShowMouseCursor(true);
            FInputModeGameAndUI Mode;
            Mode.SetHideCursorDuringCapture(false);
            Controller->SetInputMode(Mode);
        }

        void BeginPlay()
        {
            World->SetBegunPlay(true);
            Controller->DispatchBeginPlay();
        }

        void CheckGameplay(FAutomationTestBase& Test, const TCHAR* Phase)
        {
            Test.TestEqual(FString::Printf(TEXT("%s: controller is Gameplay"), Phase), Controller->GetControlMode(), ERPGControlMode::Gameplay);
            Test.TestFalse(FString::Printf(TEXT("%s: Gameplay hides the cursor"), Phase), Controller->ShouldShowMouseCursor());
            const EMouseCaptureMode Capture = Viewport->GetMouseCaptureMode();
            Test.TestTrue(FString::Printf(TEXT("%s: Gameplay captures mouse without holding a button"), Phase),
                Capture == EMouseCaptureMode::CapturePermanently || Capture == EMouseCaptureMode::CapturePermanently_IncludingInitialMouseDown);
            Test.TestTrue(FString::Printf(TEXT("%s: Gameplay requests high precision mouse"), Phase),
                Player->GetSlateOperations().ShouldUseHighPrecisionMouse());
        }

        ~FFixture()
        {
            Controller->Destroy();
            World->SetBegunPlay(false);
            World->DestroyWorld(false);
            Player->PlayerController = nullptr;
            Game->RemoveLocalPlayer(Player.Get());
            SceneViewport->SetViewportClient(nullptr);
            SceneViewport.Reset();
            Widget.Reset();
            Game->Shutdown();
            GEngine->DestroyWorldContext(World);
        }
    };
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUIControlGameplayMouseTest, "IronicRPG.UIFramework.Input.GameplayMouseRouting",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FUIControlGameplayMouseTest::RunTest(const FString&)
{
    UIControlInputTests::FFixture F;
    TestEqual(TEXT("The fixture starts in button-only mouse capture"), F.Viewport->GetMouseCaptureMode(), EMouseCaptureMode::CaptureDuringMouseDown);
    F.BeginPlay();
    TestNull(TEXT("No stacked widget is retaining the cursor"), F.UI->GetTopInteractiveWidget());
    F.CheckGameplay(*this, TEXT("BeginPlay"));
    UEnhancedInputLocalPlayerSubsystem* Input = F.Player->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
    TestFalse(TEXT("Gameplay does not enable the UI input mapping"), Input->HasMappingContext(F.UIContext));

    // The normal mode setter must restore routing as reliably as a dialogue's paired source request.
    for (int32 Index = 0; Index < 2; ++Index)
    {
        F.Controller->SetControlMode(ERPGControlMode::UI);
        TestFalse(TEXT("Entering UI mode before a page opens keeps the cursor hidden"), F.Controller->ShouldShowMouseCursor());
        TestEqual(TEXT("Direct UI mode releases permanent capture"), F.Viewport->GetMouseCaptureMode(), EMouseCaptureMode::CaptureDuringMouseDown);
        TestTrue(TEXT("UI mode enables its mapping"), Input->HasMappingContext(F.UIContext));
        F.SeedUI();
        F.Controller->SetControlMode(ERPGControlMode::Gameplay);
        F.CheckGameplay(*this, TEXT("UI to Gameplay"));
        TestFalse(TEXT("Returning Gameplay disables the UI mapping"), Input->HasMappingContext(F.UIContext));
    }

    TestTrue(TEXT("A focused UI source is accepted"), F.UI->RequestUIControl(F.UI));
    TestFalse(TEXT("Acquiring UI control before pushing a page keeps the cursor hidden"), F.Controller->ShouldShowMouseCursor());
    F.UI->ReleaseUIControl(F.UI);
    F.CheckGameplay(*this, TEXT("Focused source release"));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUIControlMenuAuthorityTest, "IronicRPG.UIFramework.WidgetStack.MenuShortcutAuthority",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FUIControlMenuAuthorityTest::RunTest(const FString&)
{
    UIControlInputTests::FFixture F;
    UClass* RootClass = LoadClass<URPGRootUILayout>(nullptr, TEXT("/Game/WB_RootLayout.WB_RootLayout_C"));
    if (!TestNotNull(TEXT("Root layout class"), RootClass))
    {
        return false;
    }
    FindFProperty<FClassProperty>(F.UI->GetClass(), TEXT("RootLayoutClass"))->SetObjectPropertyValue_InContainer(F.UI, RootClass);
    F.BeginPlay();

    const FGameplayTag PauseTag = FGameplayTag::RequestGameplayTag(TEXT("Menu.State.PauseMenuOpening"));
    const FGameplayTag MapTag = FGameplayTag::RequestGameplayTag(TEXT("Menu.State.MapMenuOpening"));
    const ERPGUILayer Menu = ERPGUILayer::Menu;
    const ERPGUILayer System = ERPGUILayer::System;
    const FRPGUIOpenArgs Args;
    UClass* PageClass = UMenuBase::StaticClass();

    TestTrue(TEXT("An empty slot accepts a valid shortcut"), F.UI->CanUseMenuShortcut(MapTag));
    TestFalse(TEXT("A shortcut requires a tag"), F.UI->CanUseMenuShortcut(FGameplayTag()));
    TestNull(TEXT("System pages cannot claim Menu authority"), F.UI->PushWidget(System, PageClass, Args, true, MapTag));
    AddExpectedError(TEXT("PushWidget failed: WidgetClass is null."), EAutomationExpectedErrorFlags::Exact, 1);
    TestNull(TEXT("A failed push has no owner"), F.UI->PushWidget(Menu, nullptr, Args, true, PauseTag));
    TestFalse(TEXT("A failed push leaves the slot empty"), F.UI->GetMenuAuthorityTag().IsValid());

    UWidgetBase* Pause = F.UI->PushWidget(Menu, PageClass, Args, true, PauseTag);
    if (!TestNotNull(TEXT("The pause page can claim the slot"), Pause))
    {
        return false;
    }
    TestEqual(TEXT("The owner is the pushed instance"), F.UI->GetMenuAuthorityWidget(), Pause);
    TestTrue(TEXT("The owning shortcut can toggle the foreground page"), F.UI->CanUseMenuShortcut(PauseTag));
    TestFalse(TEXT("The map shortcut cannot replace pause"), F.UI->CanUseMenuShortcut(MapTag));
    TestNull(TEXT("A different tag cannot claim an occupied slot"), F.UI->PushWidget(Menu, PageClass, Args, true, MapTag));
    TestNull(TEXT("The same tag cannot claim a duplicate slot"), F.UI->PushWidget(Menu, PageClass, Args, true, PauseTag));

    UWidgetBase* Overlay = F.UI->PushWidget(Menu, PageClass, Args, false);
    if (!TestNotNull(TEXT("An untagged page can overlay an owner"), Overlay))
    {
        return false;
    }
    TestTrue(TEXT("The prior page stays visible for an overlay"), Pause->IsVisible());
    TestTrue(TEXT("Pause retains exact authority under an overlay"), F.UI->HasMenuAuthorityTag(PauseTag));
    TestFalse(TEXT("A covered owner cannot toggle"), F.UI->CanUseMenuShortcut(PauseTag));
    TestFalse(TEXT("An untagged page does not make Map eligible"), F.UI->CanUseMenuShortcut(MapTag));
    UWidgetBase* Child = F.UI->PushWidget(Menu, PageClass, Args);
    TestNotNull(TEXT("An untagged page can also hide its predecessor"), Child);
    TestTrue(TEXT("PopTo restores the owning page"), F.UI->PopToWidget(Menu, Pause));
    TestTrue(TEXT("The restored owner can toggle"), F.UI->CanUseMenuShortcut(PauseTag));

    UWidgetBase* Cover = F.UI->PushWidget(System, PageClass, Args);
    TestNotNull(TEXT("An untagged System page can cover the owning page"), Cover);
    TestFalse(TEXT("The owning shortcut respects a higher layer"), F.UI->CanUseMenuShortcut(PauseTag));
    F.UI->CloseTopWidget(System);
    TestTrue(TEXT("Removing the System cover restores the shortcut"), F.UI->CanUseMenuShortcut(PauseTag));

    Child = F.UI->PushWidget(Menu, PageClass, Args);
    F.UI->RemoveWidget(Menu, Pause);
    TestEqual(TEXT("Removing a covered owner preserves the child"), F.UI->GetTopWidget(Menu), Child);
    TestTrue(TEXT("Removing a covered owner releases its claim"), F.UI->CanUseMenuShortcut(MapTag));
    TestNotNull(TEXT("The map can claim the released slot"), F.UI->PushWidget(Menu, PageClass, Args, true, MapTag));
    TestTrue(TEXT("Clearing the layer succeeds"), F.UI->CloseAllWidgetsInLayer(Menu));
    TestNull(TEXT("Clearing the layer releases the new owner"), F.UI->GetMenuAuthorityWidget());
    TestTrue(TEXT("A new push can claim the slot after clear"), F.UI->CanUseMenuShortcut(PauseTag));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUIControlExclusiveMenuTest, "IronicRPG.UIFramework.WidgetStack.ExclusiveMenu",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FUIControlExclusiveMenuTest::RunTest(const FString&)
{
    UIControlInputTests::FFixture F;
    UClass* RootClass = LoadClass<URPGRootUILayout>(nullptr, TEXT("/Game/WB_RootLayout.WB_RootLayout_C"));
    if (!TestNotNull(TEXT("Root layout class"), RootClass)) { return false; }
    FindFProperty<FClassProperty>(F.UI->GetClass(), TEXT("RootLayoutClass"))->SetObjectPropertyValue_InContainer(F.UI, RootClass);
    F.BeginPlay();

    const FGameplayTag PauseTag = FGameplayTag::RequestGameplayTag(TEXT("Menu.State.PauseMenuOpening"));
    const FGameplayTag ExclusiveTag = FGameplayTag::RequestGameplayTag(TEXT("Menu.State.MapMenuOpening"));
    const FGuid RequestId = FGuid::NewGuid();
    const FGuid OtherRequest = FGuid::NewGuid();
    const FRPGUIOpenArgs Args;
    const ERPGUILayer Menu = ERPGUILayer::Menu;
    UClass* PageClass = UMenuBase::StaticClass();

    TestNotNull(TEXT("An ordinary page owns the Menu stack before the lock"), F.UI->PushWidget(Menu, PageClass, Args, true, PauseTag));
    TestTrue(TEXT("The request reserves the menu before pushing a page"), F.UI->BeginExclusiveMenu(RequestId, ExclusiveTag));
    TestEqual(TEXT("Waiting disables input"), F.Controller->GetControlMode(), ERPGControlMode::None);
    TestFalse(TEXT("A shortcut cannot toggle the older page"), F.UI->CanUseMenuShortcut(PauseTag));
    TestNull(TEXT("An untagged System push is refused"), F.UI->PushWidget(ERPGUILayer::System, PageClass, Args));
    TestNull(TEXT("Only the request owner can push"), F.UI->PushExclusiveMenu(OtherRequest, PageClass, Args));
    TestNull(TEXT("The existing authority must be removed before the owner can push"), F.UI->PushExclusiveMenu(RequestId, PageClass, Args));
    F.UI->CloseAllMenus();

    UWidgetBase* ExclusivePage = F.UI->PushExclusiveMenu(RequestId, PageClass, Args);
    if (!TestNotNull(TEXT("The owner can push after cleanup"), ExclusivePage)) { return false; }
    F.UI->SetExclusiveMenuInputEnabled(RequestId, true);
    TestEqual(TEXT("The reserved page accepts UI input"), F.Controller->GetControlMode(), ERPGControlMode::UI);
    TestTrue(TEXT("The pushed page owns the configured authority"), F.UI->HasMenuAuthorityTag(ExclusiveTag));
    TestNull(TEXT("A direct push using the reserved tag is refused"), F.UI->PushWidget(Menu, PageClass, Args, true, ExclusiveTag));

    F.UI->Cancel();
    F.UI->RemoveWidget(Menu, ExclusivePage);
    F.UI->EndExclusiveMenu(OtherRequest, ERPGControlMode::Gameplay);
    F.Controller->SetControlMode(ERPGControlMode::Gameplay);
    TestEqual(TEXT("Stale controls cannot close the page"), F.UI->GetTopWidget(Menu), ExclusivePage);
    TestEqual(TEXT("Unrelated mode requests cannot re-enable gameplay"), F.Controller->GetControlMode(), ERPGControlMode::UI);
    F.UI->EndExclusiveMenu(RequestId, ERPGControlMode::Gameplay);
    TestNull(TEXT("Release removes the owner"), F.UI->GetTopWidget(Menu));
    TestEqual(TEXT("Release restores gameplay control"), F.Controller->GetControlMode(), ERPGControlMode::Gameplay);
    TestTrue(TEXT("Menu shortcuts can open again"), F.UI->CanUseMenuShortcut(PauseTag));
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUIControlWidgetMouseTest, "IronicRPG.UIFramework.Input.WidgetMouseAssistance",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FUIControlWidgetMouseTest::RunTest(const FString&)
{
    UIControlInputTests::FFixture F;
    FSlateApplication& App = FSlateApplication::Get();
    const TSharedRef<SWindow> Window = SNew(SWindow).ClientSize(FVector2D(480.0, 360.0))
        .FocusWhenFirstShown(false).ActivationPolicy(EWindowActivationPolicy::Never)[F.Widget.ToSharedRef()];
    App.AddWindow(Window);
    ON_SCOPE_EXIT { App.DestroyWindowImmediately(Window); };
    F.SceneViewport->SetInitialSize(FIntPoint(480, 360));

    UClass* RootClass = LoadClass<URPGRootUILayout>(nullptr, TEXT("/Game/WB_RootLayout.WB_RootLayout_C"));
    if (!TestNotNull(TEXT("Root layout class"), RootClass))
    {
        return false;
    }
    FindFProperty<FClassProperty>(F.UI->GetClass(), TEXT("RootLayoutClass"))->SetObjectPropertyValue_InContainer(F.UI, RootClass);
    UInputAction* ConfirmAction = NewObject<UInputAction>(F.UI);
    F.UIContext->MapKey(ConfirmAction, EKeys::Gamepad_FaceButton_Bottom);
    FindFProperty<FObjectProperty>(F.UI->GetClass(), TEXT("ConfirmAction"))->SetObjectPropertyValue_InContainer(F.UI, ConfirmAction);
    UInputAction* CancelAction = NewObject<UInputAction>(F.UI);
    F.UIContext->MapKey(CancelAction, EKeys::Escape);
    FindFProperty<FObjectProperty>(F.UI->GetClass(), TEXT("CancelAction"))->SetObjectPropertyValue_InContainer(F.UI, CancelAction);
    UInputAction* NavigateAction = NewObject<UInputAction>(F.UI);
    NavigateAction->ValueType = EInputActionValueType::Axis2D;
    F.UIContext->MapKey(NavigateAction, EKeys::W);
    FindFProperty<FObjectProperty>(F.UI->GetClass(), TEXT("NavigateAction"))->SetObjectPropertyValue_InContainer(F.UI, NavigateAction);
    F.BeginPlay();
    UMenuBase* Page = Cast<UMenuBase>(F.UI->PushWidget(ERPGUILayer::Menu, UMenuBase::StaticClass(), FRPGUIOpenArgs()));
    UPanelWidget* HUDLayer = F.UI->GetRootLayout() ? F.UI->GetRootLayout()->GetHUDLayer() : nullptr;
    if (!TestNotNull(TEXT("Managed page"), Page) || !TestNotNull(TEXT("HUD layer"), HUDLayer))
    {
        return false;
    }
    Page->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
    UButton* Button = NewObject<UButton>(HUDLayer);
    UOverlaySlot* Slot = CastChecked<UOverlaySlot>(HUDLayer->AddChild(Button));
    Slot->SetHorizontalAlignment(HAlign_Fill);
    Slot->SetVerticalAlignment(VAlign_Fill);

    auto Paint = [&]
    {
        Window->SlatePrepass(App.GetApplicationScale() * Window->GetDPIScaleFactor());
        FSlateWindowElementList Elements(Window);
        Window->PaintWindow(App.GetCurrentTime(), 0.016f, Elements, FWidgetStyle(), true);
    };
    Paint();
    const TSharedPtr<SWidget> SlateButton = Button->GetCachedWidget();
    if (!TestTrue(TEXT("The UMG button was rebuilt"), SlateButton.IsValid()))
    {
        return false;
    }
    const FGeometry ButtonGeometry = SlateButton->GetTickSpaceGeometry();
    const FVector2D Position = ButtonGeometry.LocalToAbsolute(ButtonGeometry.GetLocalSize() * 0.5);
    const int32 UserIndex = App.GetUserIndexForMouse();
    const FVector2D OriginalCursorPosition = App.GetCursorPos();
    ON_SCOPE_EXIT { App.SetCursorPos(OriginalCursorPosition); };
    auto Move = [&](bool bSynthetic, FVector2D Delta)
    {
        const FPointerEvent Event(UserIndex, FSlateApplication::CursorPointerIndex, Position, Position - Delta,
            App.GetPressedMouseButtons(), EKeys::Invalid, 0.0f, App.GetModifierKeys());
        App.ProcessMouseMoveEvent(Event, bSynthetic);
    };
    int32 Clicks = 0;
    StaticCastSharedPtr<SButton>(SlateButton)->SetOnClicked(FOnClicked::CreateLambda([&Clicks]
    {
        ++Clicks;
        return FReply::Handled();
    }));
    auto MouseButton = [&](bool bDown)
    {
        TSet<FKey> Pressed;
        if (bDown) { Pressed.Add(EKeys::LeftMouseButton); }
        const FPointerEvent Event(UserIndex, FSlateApplication::CursorPointerIndex, Position, Position, Pressed,
            EKeys::LeftMouseButton, 0.0f, App.GetModifierKeys());
        if (bDown) { App.ProcessMouseButtonDownEvent(Window->GetNativeWindow(), Event); }
        else { App.ProcessMouseButtonUpEvent(Event); }
    };

    TestFalse(TEXT("Pages default to keyboard and gamepad"), Page->ShouldShowMouseCursor());
    TestTrue(TEXT("Manual centering remains available"), Page->CenterMouseInViewport());
    const FIntPoint Size = F.SceneViewport->GetSizeXY();
    TestEqual(TEXT("Manual center X"), F.SceneViewport->GetMouseX(), Size.X / 2);
    TestEqual(TEXT("Manual center Y"), F.SceneViewport->GetMouseY(), Size.Y / 2);
    TestTrue(TEXT("Explicit coordinates clamp to the viewport"), Page->SetMousePositionInViewport(FVector2D(-10, Size.Y + 10)));
    TestEqual(TEXT("Clamped X"), F.SceneViewport->GetMouseX(), 0);
    TestEqual(TEXT("Clamped Y"), F.SceneViewport->GetMouseY(), Size.Y - 1);
    App.SetCursorPos(Position);
    Move(false, FVector2D(5, 0));
    Move(true, FVector2D::ZeroVector);
    TestFalse(TEXT("Movement cannot reveal a disabled cursor"), F.Controller->ShouldShowMouseCursor());
    TestFalse(TEXT("A disabled mouse cannot hover"), Button->IsHovered());
    MouseButton(true);
    TestFalse(TEXT("A disabled mouse cannot press the button"), Button->IsPressed());
    MouseButton(false);
    TestEqual(TEXT("A disabled mouse cannot click"), Clicks, 0);
    const FPointerEvent Wheel(UserIndex, FSlateApplication::CursorPointerIndex, Position, Position, App.GetPressedMouseButtons(),
        EKeys::MouseWheelAxis, 1.0f, App.GetModifierKeys());
    TestTrue(TEXT("Disabled mouse wheel input is consumed before it reaches the viewport"), App.ProcessMouseWheelOrGestureEvent(Wheel, nullptr));
    TestTrue(TEXT("Keyboard focus still works under the shield"), App.SetUserFocus(UserIndex, SlateButton));

    UClass* MapClass = LoadClass<UWidgetBase>(nullptr, TEXT("/Script/RPGGameplay.RPGWorldMapWidgetTest"));
    if (!TestNotNull(TEXT("World Map widget class"), MapClass)) { return false; }
    UWidgetBase* Map = F.UI->PushWidget(ERPGUILayer::Modal, MapClass, FRPGUIOpenArgs());
    const FFloatProperty* Zoom = FindFProperty<FFloatProperty>(MapClass, TEXT("ViewZoom"));
    if (!TestNotNull(TEXT("World Map page"), Map) || !TestNotNull(TEXT("World Map zoom"), Zoom)) { return false; }
    Paint();
    const float InitialZoom = Zoom->GetPropertyValue_InContainer(Map);
    TestTrue(TEXT("The foreground map handles the hidden wheel"), App.ProcessMouseWheelOrGestureEvent(Wheel, nullptr));
    TestTrue(TEXT("The hidden wheel zooms the map in"), Zoom->GetPropertyValue_InContainer(Map) > InitialZoom);
    TestFalse(TEXT("Zooming does not reveal the pointer"), F.Controller->ShouldShowMouseCursor());
    const FPointerEvent WheelDown(UserIndex, FSlateApplication::CursorPointerIndex, Position, Position, App.GetPressedMouseButtons(),
        EKeys::MouseWheelAxis, -1.0f, App.GetModifierKeys());
    App.ProcessMouseWheelOrGestureEvent(WheelDown, nullptr);
    TestEqual(TEXT("The hidden wheel zooms the map back out"), Zoom->GetPropertyValue_InContainer(Map), InitialZoom);
    F.UI->PushWidget(ERPGUILayer::System, UMenuBase::StaticClass(), FRPGUIOpenArgs());
    App.ProcessMouseWheelOrGestureEvent(Wheel, nullptr);
    TestEqual(TEXT("The hidden wheel does not zoom a covered map"), Zoom->GetPropertyValue_InContainer(Map), InitialZoom);
    F.UI->CloseTopWidget(ERPGUILayer::System);
    F.UI->CloseTopWidget(ERPGUILayer::Modal);

    UMenuBase* OptIn = CreateWidget<UMenuBase>(F.Controller, UMenuBase::StaticClass());
    FBoolProperty* UseMouse = FindFProperty<FBoolProperty>(UWidgetBase::StaticClass(), TEXT("bShowMouseCursor"));
    if (!TestNotNull(TEXT("Mouse-enabled page"), OptIn) || !TestNotNull(TEXT("Use Mouse setting"), UseMouse)) { return false; }
    UseMouse->SetPropertyValue_InContainer(OptIn, true);
    F.UI->GetRootLayout()->GetModalStack()->PushWidget(OptIn);
    OptIn->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
    Paint();
    Move(true, FVector2D(5, 0));
    Move(false, FVector2D::ZeroVector);
    TestFalse(TEXT("The opt-in page waits for movement"), F.Controller->ShouldShowMouseCursor());
    Button->SetClickMethod(EButtonClickMethod::MouseUp);
    MouseButton(true);
    Move(false, FVector2D(5, 0));
    TestTrue(TEXT("Movement enables the opted-in mouse"), F.Controller->ShouldShowMouseCursor());
    Paint();
    Move(true, FVector2D::ZeroVector);
    TestTrue(TEXT("The opted-in mouse can hover"), Button->IsHovered());
    MouseButton(false);
    TestEqual(TEXT("Enabling the mouse while held does not turn a blocked press into a click"), Clicks, 0);
    Button->SetClickMethod(EButtonClickMethod::DownAndUp);
    MouseButton(true);
    MouseButton(false);
    TestEqual(TEXT("The opted-in mouse can click"), Clicks, 1);

    UMenuBase* ChildPage = CreateWidget<UMenuBase>(F.Controller, UMenuBase::StaticClass());
    ChildPage->SetIsFocusable(true);
    UseMouse->SetPropertyValue_InContainer(ChildPage, true);
    auto* Stack = F.UI->GetRootLayout()->GetModalStack();
    const FVector2D BeforePush = App.GetCursorPos();
    Button->SetClickMethod(EButtonClickMethod::MouseUp);
    MouseButton(true);
    TestTrue(TEXT("A second mouse-enabled page pushes onto the same stack"), Stack->PushWidget(ChildPage));
    TestTrue(TEXT("Pushing another mouse page keeps the cursor visible without movement"), F.Controller->ShouldShowMouseCursor());
    ChildPage->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
    Paint();
    MouseButton(false);
    TestEqual(TEXT("A mouse-up from the previous page cannot click in the new page"), Clicks, 1);
    Button->SetClickMethod(EButtonClickMethod::DownAndUp);
    F.Controller->SetControlMode(ERPGControlMode::UI);
    FModifyContextOptions Immediate;
    Immediate.bForceImmediately = true;
    F.Player->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>()->RequestRebuildControlMappings(Immediate);
    App.SetUserFocus(UserIndex, F.Widget);
    App.ProcessKeyDownEvent(FKeyEvent(EKeys::Tab, App.GetModifierKeys(), UserIndex, false, 0, 0));
    TestTrue(TEXT("The global menu toggle key does not switch the active mouse mode"), F.Controller->ShouldShowMouseCursor());
    App.ProcessKeyUpEvent(FKeyEvent(EKeys::Tab, App.GetModifierKeys(), UserIndex, false, 0, 0));
    TestTrue(TEXT("The pushed page owns Slate focus"), App.SetUserFocus(UserIndex, ChildPage->GetCachedWidget()));
    App.ProcessKeyDownEvent(FKeyEvent(EKeys::Escape, App.GetModifierKeys(), UserIndex, false, 0, 0));
    TestTrue(TEXT("The return key keeps mouse mode before Enhanced Input dispatch"), F.Controller->ShouldShowMouseCursor());
    F.Controller->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::Escape, IE_Pressed, 1.0f));
    F.Controller->PlayerInput->ProcessInputStack({F.Controller->InputComponent}, 0.016f, false);
    TestTrue(TEXT("The bound Cancel action pops the covering page"), F.UI->GetTopWidget(ERPGUILayer::Modal) == OptIn);
    F.Controller->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::Escape, IE_Released, 0.0f));
    App.ProcessKeyUpEvent(FKeyEvent(EKeys::Escape, App.GetModifierKeys(), UserIndex, false, 0, 0));
    TestTrue(TEXT("Popping back to the mouse page keeps the cursor visible without movement"), F.Controller->ShouldShowMouseCursor());
    TestTrue(TEXT("Push and pop keep the stationary cursor position"), App.GetCursorPos().Equals(BeforePush, 0.01f));

    UMenuBase* KeyboardPage = CreateWidget<UMenuBase>(F.Controller, UMenuBase::StaticClass());
    TestTrue(TEXT("A keyboard-only page can cover the current mouse page"), Stack->PushWidget(KeyboardPage));
    TestFalse(TEXT("The keyboard-only page suppresses the cursor"), F.Controller->ShouldShowMouseCursor());
    F.UI->CloseTopWidget(ERPGUILayer::Modal);
    TestTrue(TEXT("The underlying page resumes mouse mode after a programmatic pop"), F.Controller->ShouldShowMouseCursor());
    TestTrue(TEXT("The keyboard-only page can open again"), Stack->PushWidget(KeyboardPage));
    F.UI->SwitchUIPage(FInputActionValue(1.0f));
    F.UI->CloseTopWidget(ERPGUILayer::Modal);
    TestFalse(TEXT("Keyboard input on the covering page keeps the underlying mouse page hidden"), F.Controller->ShouldShowMouseCursor());
    // The restored page is visible. Keep this fixture's test buttons in the HUD hit path.
    OptIn->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
    Paint();
    App.SetCursorPos(Position + FVector2D(2, 0));
    const FPointerEvent ResumeMouse(UserIndex, FSlateApplication::CursorPointerIndex, App.GetCursorPos(), BeforePush,
        App.GetPressedMouseButtons(), EKeys::Invalid, 0.0f, App.GetModifierKeys());
    App.ProcessMouseMoveEvent(ResumeMouse, false);
    TestTrue(TEXT("Physical movement returns to mouse mode after pop"), F.Controller->ShouldShowMouseCursor());

    App.SetUserFocus(UserIndex, F.Widget);
    App.ProcessKeyDownEvent(FKeyEvent(EKeys::Down, App.GetModifierKeys(), UserIndex, false, 0, 0));
    TestFalse(TEXT("A Slate navigation key hides the mouse even with viewport focus"), F.Controller->ShouldShowMouseCursor());
    App.FinishedInputThisFrame();
    TestFalse(TEXT("Hidden mouse clears the previous button hover"), Button->IsHovered());
    const FVector2D PositionAfterKey = App.GetCursorPos();
    const FPointerEvent QueuedMove(UserIndex, FSlateApplication::CursorPointerIndex, PositionAfterKey, PositionAfterKey - FVector2D(5, 0),
        App.GetPressedMouseButtons(), EKeys::Invalid, 0.0f, App.GetModifierKeys());
    App.ProcessMouseMoveEvent(QueuedMove, false);
    TestFalse(TEXT("A queued delta at the stationary cursor does not undo keyboard input"), F.Controller->ShouldShowMouseCursor());
    App.SetCursorPos(Position - FVector2D(5, 0));
    const FPointerEvent RealMove(UserIndex, FSlateApplication::CursorPointerIndex, App.GetCursorPos(), Position,
        App.GetPressedMouseButtons(), EKeys::Invalid, 0.0f, App.GetModifierKeys());
    App.ProcessMouseMoveEvent(RealMove, false);
    TestTrue(TEXT("Actual movement returns control to the mouse"), F.Controller->ShouldShowMouseCursor());

    UClass* PauseButtonClass = LoadClass<UInteractiveWidget>(nullptr, TEXT("/Game/UI/PauseMenu/WB_PauseMenuButton.WB_PauseMenuButton_C"));
    if (!TestNotNull(TEXT("Pause button class"), PauseButtonClass)) { return false; }
    UInteractiveWidget* PauseButton = CreateWidget<UInteractiveWidget>(F.Controller, PauseButtonClass);
    Button->SetVisibility(ESlateVisibility::HitTestInvisible);
    UOverlaySlot* PauseButtonSlot = CastChecked<UOverlaySlot>(HUDLayer->AddChild(PauseButton));
    PauseButtonSlot->SetHorizontalAlignment(HAlign_Left);
    PauseButtonSlot->SetVerticalAlignment(VAlign_Top);
    Paint();
    const TSharedPtr<SWidget> SlatePauseButton = PauseButton->GetCachedWidget();
    const FObjectProperty* HoverProperty = FindFProperty<FObjectProperty>(UInteractiveWidget::StaticClass(), TEXT("HoverAnimation"));
    UWidgetAnimation* Hover = Cast<UWidgetAnimation>(HoverProperty->GetObjectPropertyValue_InContainer(PauseButton));
    if (!TestNotNull(TEXT("Pause button hover animation"), Hover) || !SlatePauseButton) { return false; }
    const FGeometry& PauseGeometry = SlatePauseButton->GetTickSpaceGeometry();
    const FVector2D OverPauseButton = PauseGeometry.LocalToAbsolute(PauseGeometry.GetLocalSize() * 0.5);
    auto RoutePointer = [&](FVector2D Target, FVector2D From)
    {
        App.SetCursorPos(Target);
        const FPointerEvent Event(UserIndex, FSlateApplication::CursorPointerIndex, App.GetCursorPos(), From,
            App.GetPressedMouseButtons(), EKeys::Invalid, 0.0f, App.GetModifierKeys());
        App.ProcessMouseMoveEvent(Event, false);
    };
    RoutePointer(OverPauseButton, Position);
    TestTrue(TEXT("Pointer enters the actual pause button"), PauseButton->IsHovered());
    const float MidHover = (Hover->GetEndTime() - Hover->GetStartTime()) * 0.5f;
    PauseButton->SetAnimationCurrentTime(Hover, MidHover);
    PauseButton->FlushAnimations();
    const float BeforeLeave = PauseButton->GetAnimationCurrentTime(Hover);
    RoutePointer(Position, OverPauseButton);
    TestFalse(TEXT("The pause button loses hover on leaving for empty space"), PauseButton->IsHovered());
    TestFalse(TEXT("The hover animation reverses on mouse leave"), PauseButton->IsAnimationPlayingForward(Hover));
    TestTrue(TEXT("Mouse leave reverses from the current position without flashing fully highlighted"),
        FMath::IsNearlyEqual(PauseButton->GetAnimationCurrentTime(Hover), BeforeLeave, 0.02f));
    App.OnPreTick().Broadcast(Hover->GetEndTime() - Hover->GetStartTime() + 0.1f);
    PauseButton->FlushAnimations();
    TestFalse(TEXT("The reverse animation completes without hovering another button"), PauseButton->IsAnimationPlaying(Hover));

    UInteractiveWidget* SecondButton = CreateWidget<UInteractiveWidget>(F.Controller, PauseButtonClass);
    UOverlaySlot* SecondSlot = CastChecked<UOverlaySlot>(HUDLayer->AddChild(SecondButton));
    SecondSlot->SetHorizontalAlignment(HAlign_Right);
    SecondSlot->SetVerticalAlignment(VAlign_Top);
    UGridWidget* Navigation = CreateWidget<UGridWidget>(F.Controller, UGridWidget::StaticClass());
    Navigation->RegisterNavigationRegion(TEXT("PauseButtons"), HUDLayer, ERPGNavigationRegionLayout::HorizontalList);
    const TSharedRef<SWidget> SlateNavigation = Navigation->TakeWidget();
    if (!TestTrue(TEXT("Keyboard selection starts on the first button"), Navigation->SetNavigationFocusById(PauseButton->GetFName())))
    {
        return false;
    }
    Paint();
    const FGeometry& SecondGeometry = SecondButton->GetCachedWidget()->GetTickSpaceGeometry();
    const FVector2D OverSecondButton = SecondGeometry.LocalToAbsolute(SecondGeometry.GetLocalSize() * 0.5);
    UWidgetAnimation* SecondHover = Cast<UWidgetAnimation>(HoverProperty->GetObjectPropertyValue_InContainer(SecondButton));
    if (!TestNotNull(TEXT("Second pause button hover animation"), SecondHover)) { return false; }
    TestTrue(TEXT("Keyboard-selected pause button lights up"), PauseButton->IsAnimationPlayingForward(Hover));
    RoutePointer(OverSecondButton, Position);
    TestTrue(TEXT("Pointer moves navigation focus to the second button"), Navigation->GetFocusedNavigationWidget() == SecondButton);
    TestFalse(TEXT("Pointer focus reverses the previous keyboard highlight"), PauseButton->IsAnimationPlayingForward(Hover));
    RoutePointer(Position, OverSecondButton);
    TestFalse(TEXT("Leaving for empty space clears Slate hit hover"), SecondButton->IsHovered());
    TestTrue(TEXT("Leaving for empty space keeps the navigation highlight"), SecondButton->IsAnimationPlayingForward(SecondHover));
    TestTrue(TEXT("Leaving for empty space keeps navigation focus"), Navigation->GetFocusedNavigationWidget() == SecondButton);
    RoutePointer(OverPauseButton, Position);
    TestTrue(TEXT("Hovering another button transfers navigation focus"), Navigation->GetFocusedNavigationWidget() == PauseButton);
    TestFalse(TEXT("Hovering another button reverses the previous pointer highlight"), SecondButton->IsAnimationPlayingForward(SecondHover));

    UseMouse->SetPropertyValue_InContainer(Navigation, true);
    F.UI->GetRootLayout()->GetSystemStack()->PushWidget(Navigation);
    TestTrue(TEXT("Moving to a higher UI layer preserves mouse mode"), F.Controller->ShouldShowMouseCursor());
    Navigation->SetVisibility(ESlateVisibility::SelfHitTestInvisible);
    Paint();
    RoutePointer(Position, OverPauseButton);
    Paint();
    RoutePointer(OverPauseButton, Position);
    TestTrue(TEXT("The stationary cursor starts over the first navigation button"), PauseButton->IsHovered());
    TestTrue(TEXT("The cursor is visible before navigating"), F.Controller->ShouldShowMouseCursor());
    F.UI->Navigate(FInputActionValue(FVector2D(1, 0)));
    TestTrue(TEXT("The first navigation input advances to the second button"), Navigation->GetFocusedNavigationWidget() == SecondButton);
    const FPointerEvent StationaryMove(UserIndex, FSlateApplication::CursorPointerIndex, App.GetCursorPos(), App.GetCursorPos(),
        App.GetPressedMouseButtons(), EKeys::Invalid, 0.0f, App.GetModifierKeys());
    App.ProcessMouseMoveEvent(StationaryMove, true);
    TestTrue(TEXT("A stationary synthetic pointer cannot restore the original button before repaint"), Navigation->GetFocusedNavigationWidget() == SecondButton);
    RoutePointer(OverPauseButton + FVector2D(2, 0), OverPauseButton);
    TestTrue(TEXT("Real movement immediately gives control back to the mouse"), F.Controller->ShouldShowMouseCursor());
    TestTrue(TEXT("Real movement can select the original button again"), Navigation->GetFocusedNavigationWidget() == PauseButton);
    F.UI->StopNavigate(FInputActionValue(FVector2D::ZeroVector));
    F.UI->CloseTopWidget(ERPGUILayer::System);
    TestTrue(TEXT("Returning from a higher UI layer preserves mouse mode"), F.Controller->ShouldShowMouseCursor());
    Paint();
    RoutePointer(Position, OverPauseButton);
    SecondButton->RemoveFromParent();
    PauseButton->RemoveFromParent();
    Button->SetVisibility(ESlateVisibility::Visible);
    Paint();

    App.SetUserFocus(UserIndex, F.Widget);
    App.ProcessKeyDownEvent(FKeyEvent(EKeys::W, App.GetModifierKeys(), UserIndex, false, 0, 0));
    TestFalse(TEXT("A mapped navigation key hides the mouse before Enhanced Input ticks"), F.Controller->ShouldShowMouseCursor());
    App.ProcessKeyUpEvent(FKeyEvent(EKeys::W, App.GetModifierKeys(), UserIndex, false, 0, 0));
    App.FinishedInputThisFrame();
    RoutePointer(Position + FVector2D(5, 0), Position);
    TestTrue(TEXT("The mouse can take over after a mapped navigation key"), F.Controller->ShouldShowMouseCursor());
    F.Controller->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::Gamepad_FaceButton_Bottom, IE_Pressed, 1.0f));
    F.Controller->PlayerInput->ProcessInputStack({F.Controller->InputComponent}, 0.016f, false);
    TestFalse(TEXT("Gamepad confirm hides the opted-in mouse"), F.Controller->ShouldShowMouseCursor());
    RoutePointer(Position, Position + FVector2D(5, 0));
    Paint();
    Move(true, FVector2D::ZeroVector);
    MouseButton(true);
    TestTrue(TEXT("An enabled button captures the press"), Button->IsPressed());
    App.SetPlatformCursorVisibility(true);
    F.UI->CloseTopWidget(ERPGUILayer::Modal);
    TestEqual(TEXT("Returning to a disabled page clears the displayed cursor before repaint"), App.GetPlatformCursor()->GetType(), EMouseCursor::None);
    MouseButton(false);
    TestEqual(TEXT("Returning to a disabled page cancels a pending click before repaint"), Clicks, 1);
    TestFalse(TEXT("Disabling mouse releases the pressed button"), Button->IsPressed());
    Paint();
    Move(false, FVector2D(5, 0));
    Move(true, FVector2D::ZeroVector);
    TestFalse(TEXT("The restored keyboard page blocks hover"), Button->IsHovered());
    TestFalse(TEXT("The restored keyboard page stays hidden"), F.Controller->ShouldShowMouseCursor());
    F.UI->CloseTopWidget(ERPGUILayer::Menu);
    TestTrue(TEXT("The mouse page can open at the start of a fresh stack"), Stack->PushWidget(OptIn));
    TestFalse(TEXT("A fresh stack starts hidden even while UI control is held"), F.Controller->ShouldShowMouseCursor());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUIControlHeldMovementTest, "IronicRPG.UIFramework.Input.ResumeHeldMovement",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FUIControlHeldMovementTest::RunTest(const FString&)
{
    UIControlInputTests::FFixture F;
    const auto* GameplayAsset = LoadObject<UInputMappingContext>(nullptr, TEXT("/Game/Inputs/Gameplay/IMC_GameplayInput.IMC_GameplayInput"));
    auto* Move = LoadObject<UInputAction>(nullptr, TEXT("/Game/Inputs/Gameplay/IA_Move.IA_Move"));
    auto* Skill = LoadObject<UInputAction>(nullptr, TEXT("/Game/Inputs/Gameplay/IA_CastEquippedAbility.IA_CastEquippedAbility"));
    auto* Navigate = LoadObject<UInputAction>(nullptr, TEXT("/Game/Inputs/UI/IA_UINavigation.IA_UINavigation"));
    if (!TestNotNull(TEXT("Gameplay mappings"), GameplayAsset) || !TestNotNull(TEXT("Movement action"), Move)
        || !TestNotNull(TEXT("Skill action"), Skill) || !TestNotNull(TEXT("Navigation action"), Navigate))
    {
        return false;
    }

    auto* Gameplay = DuplicateObject(GameplayAsset, F.Controller);
    auto* CharacterControl = NewObject<UCharacterControlComponent>(F.Controller);
    FindFProperty<FObjectProperty>(CharacterControl->GetClass(), TEXT("MoveAction"))->SetObjectPropertyValue_InContainer(CharacterControl, Move);
    FindFProperty<FObjectProperty>(CharacterControl->GetClass(), TEXT("InputMappingContext"))->SetObjectPropertyValue_InContainer(CharacterControl, Gameplay);
    F.Controller->AddInstanceComponent(CharacterControl);
    CharacterControl->RegisterComponent();
    F.UIContext->MapKey(Navigate, EKeys::W);
    F.Controller->Possess(F.World->SpawnActor<APawn>());
    F.BeginPlay();

    auto* Input = F.Player->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
    auto* PlayerInput = CastChecked<UEnhancedPlayerInput>(F.Controller->PlayerInput);
    FModifyContextOptions Immediate;
    Immediate.bForceImmediately = true;
    auto RebuildMappings = [&]
    {
        Input->RequestRebuildControlMappings(Immediate);
        Input->ControlMappingsRebuiltDelegate.Broadcast();
    };
    auto TickInput = [&]
    {
        PlayerInput->ProcessInputStack({F.Controller->InputComponent}, 0.016f, false);
    };
    auto SendKey = [&](const FKey& Key, EInputEvent Event)
    {
        F.Controller->InputKey(FInputKeyEventArgs::CreateSimulated(Key, Event, Event == IE_Released ? 0.0f : 1.0f));
    };
    auto GetMove = [&]
    {
        return PlayerInput->GetActionValue(Move).Get<FVector2D>();
    };
    auto EnterUI = [&]
    {
        F.Controller->SetControlMode(ERPGControlMode::UI);
        RebuildMappings();
        TickInput();
    };
    auto ReturnToGameplay = [&]
    {
        F.Controller->SetControlMode(ERPGControlMode::Gameplay);
        RebuildMappings();
        TickInput();
    };

    EnterUI();
    SendKey(EKeys::W, IE_Pressed);
    SendKey(EKeys::D, IE_Pressed);
    SendKey(EKeys::One, IE_Pressed);
    TickInput();
    TestTrue(TEXT("UI receives W while movement is zero"), F.Controller->IsInputKeyDown(EKeys::W) && GetMove().IsNearlyZero());
    TestTrue(TEXT("The skill key is held during UI"), F.Controller->IsInputKeyDown(EKeys::One));

    F.Controller->SetControlMode(ERPGControlMode::Gameplay);
    TestFalse(TEXT("The mode change still flushes W before mappings rebuild"), F.Controller->IsInputKeyDown(EKeys::W));
    RebuildMappings();
    TickInput();
    TestTrue(TEXT("Both held movement axes resume in the first Gameplay input tick"), GetMove().X > 0.0f && GetMove().Y > 0.0f);
    TestFalse(TEXT("The held skill key stays flushed"), F.Controller->IsInputKeyDown(EKeys::One));
    TestEqual(TEXT("The equipped skill action stays idle"), PlayerInput->GetActionValue(Skill).Get<float>(), 0.0f);

    SendKey(EKeys::W, IE_Released);
    TickInput();
    TestTrue(TEXT("Releasing W leaves the held D axis active"), GetMove().X > 0.0f && FMath::IsNearlyZero(GetMove().Y));
    SendKey(EKeys::D, IE_Released);
    SendKey(EKeys::One, IE_Released);
    TickInput();
    TestTrue(TEXT("Releasing both movement keys clears the action"), GetMove().IsNearlyZero());

    SendKey(EKeys::W, IE_Pressed);
    SendKey(EKeys::One, IE_Pressed);
    TickInput();
    TestTrue(TEXT("W drives Gameplay movement before opening UI"), GetMove().Y > 0.0f);
    EnterUI();
    TestTrue(TEXT("Opening UI still clears evaluated movement"), GetMove().IsNearlyZero());
    TickInput();
    ReturnToGameplay();
    TestTrue(TEXT("W held before opening UI resumes without a second press or repeat"), GetMove().Y > 0.0f);
    TestFalse(TEXT("The held skill stays cleared across the entire round trip"), F.Controller->IsInputKeyDown(EKeys::One));
    SendKey(EKeys::W, IE_Released);
    SendKey(EKeys::One, IE_Released);
    TickInput();
    TestTrue(TEXT("Releasing W after the round trip clears movement"), GetMove().IsNearlyZero());

    SendKey(EKeys::W, IE_Pressed);
    TickInput();
    EnterUI();
    SendKey(EKeys::W, IE_Released);
    TickInput();
    ReturnToGameplay();
    TestTrue(TEXT("Releasing W inside UI clears the carried key"), GetMove().IsNearlyZero());

    SendKey(EKeys::W, IE_Pressed);
    TickInput();
    EnterUI();
    F.Controller->FlushPressedKeys();
    ReturnToGameplay();
    TestTrue(TEXT("An explicit flush while in UI cancels movement carry"), GetMove().IsNearlyZero());
    SendKey(EKeys::W, IE_Released);
    TickInput();

    EnterUI();
    SendKey(EKeys::W, IE_Pressed);
    TickInput();
    F.Controller->SetControlMode(ERPGControlMode::Gameplay);
    SendKey(EKeys::W, IE_Released);
    RebuildMappings();
    TickInput();
    TestTrue(TEXT("Release before rebuilding prevents stale movement"), GetMove().IsNearlyZero());

    EnterUI();
    Gameplay->MapKey(Move, EKeys::Up);
    Gameplay->MapKey(Skill, EKeys::W);
    SendKey(EKeys::W, IE_Pressed);
    SendKey(EKeys::Up, IE_Pressed);
    TickInput();
    F.Controller->SetControlMode(ERPGControlMode::Gameplay);
    RebuildMappings();
    TickInput();
    TestTrue(TEXT("A movement key from the effective mapping resumes"), !GetMove().IsNearlyZero() && F.Controller->IsInputKeyDown(EKeys::Up));
    TestFalse(TEXT("A key shared with another action stays flushed"), F.Controller->IsInputKeyDown(EKeys::W));
    TestEqual(TEXT("The shared key does not replay the skill"), PlayerInput->GetActionValue(Skill).Get<float>(), 0.0f);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FUIControlPreservesHoldTest, "IronicRPG.UIFramework.Input.PreserveHoldOnEntry",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FUIControlPreservesHoldTest::RunTest(const FString&)
{
    UIControlInputTests::FFixture F;
    auto* Pawn = F.World->SpawnActor<APawn>();
    F.Controller->Possess(Pawn);
    auto* ASC = NewObject<URPGAbilitySystemComponent>(Pawn);
    Pawn->AddInstanceComponent(ASC);
    ASC->RegisterComponent();
    ASC->InitAbilityActorInfo(Pawn, Pawn);

    auto* Gameplay = NewObject<UInputMappingContext>(F.Controller);
    Gameplay->MapKey(NewObject<UInputAction>(Gameplay), EKeys::One);
    auto* CharacterControl = NewObject<UCharacterControlComponent>(F.Controller);
    FindFProperty<FObjectProperty>(CharacterControl->GetClass(), TEXT("InputMappingContext"))->SetObjectPropertyValue_InContainer(CharacterControl, Gameplay);
    F.Controller->AddInstanceComponent(CharacterControl);
    CharacterControl->RegisterComponent();
    F.BeginPlay();

    auto* HoldAction = NewObject<UInputAction>(F.Controller);
    auto* Hold = NewObject<UInputTriggerHold>(HoldAction);
    Hold->HoldTimeThreshold = 0.05f;
    Hold->bIsOneShot = false;
    HoldAction->Triggers.Add(Hold);
    auto* Global = NewObject<UInputMappingContext>(F.Controller);
    Global->MapKey(HoldAction, EKeys::R);
    auto* Subsystem = F.Player->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
    FModifyContextOptions Immediate;
    Immediate.bForceImmediately = true;
    Subsystem->AddMappingContext(Global, 0, Immediate);

    int32 CancelledPresses = 0;
    ASC->RegisterInputEventListener(F.Controller, FTaggedInputEventListener::CreateLambda([&](const FTaggedInputEvent& Event)
    {
        if (Event.Phase == ETaggedInputPhase::Cancelled) { ++CancelledPresses; }
        return EInputRouteResult::PassThrough;
    }));

    int32 Opened = 0;
    int32 Completed = 0;
    auto* Enhanced = CastChecked<UEnhancedInputComponent>(F.Controller->InputComponent);
    Enhanced->BindActionValueLambda(HoldAction, ETriggerEvent::Triggered, [&](const FInputActionValue&)
    {
        if (F.Controller->GetControlMode() == ERPGControlMode::Gameplay && F.UI->RequestUIControlPreservingPressedKeys(F.Controller))
        {
            ++Opened;
        }
    });
    Enhanced->BindActionValueLambda(HoldAction, ETriggerEvent::Completed, [&](const FInputActionValue&)
    {
        ++Completed;
        F.UI->ReleaseUIControl(F.Controller);
    });

    auto Send = [&](const FKey& Key, EInputEvent Event)
    {
        F.Controller->InputKey(FInputKeyEventArgs::CreateSimulated(Key, Event, Event == IE_Released ? 0.0f : 1.0f));
    };
    auto Tick = [&]
    {
        Subsystem->RequestRebuildControlMappings(Immediate);
        Subsystem->ControlMappingsRebuiltDelegate.Broadcast();
        F.Controller->PlayerInput->ProcessInputStack({F.Controller->InputComponent}, 0.016f, false);
    };

    const FGameplayTag InputTag = FGameplayTag::RequestGameplayTag(TEXT("Input"));
    for (int32 HoldFrames : { 0, 4 })
    {
        const int32 PriorCompletions = Completed;
        ASC->AbilityInputTagPressed(InputTag);
        Send(EKeys::One, IE_Pressed);
        Send(EKeys::R, IE_Pressed);
        for (int32 Frame = 0; Frame < 8 && F.Controller->GetControlMode() == ERPGControlMode::Gameplay; ++Frame) { Tick(); }
        TestEqual(TEXT("Hold enters normal UI control"), F.Controller->GetControlMode(), ERPGControlMode::UI);
        TestTrue(TEXT("ASC input is cancelled on entry"), CancelledPresses > PriorCompletions);
        TestTrue(TEXT("Entering UI leaves R held"), F.Controller->IsInputKeyDown(EKeys::R));
        TestFalse(TEXT("UI disables the Gameplay context"), Subsystem->HasMappingContext(Gameplay));
        TestTrue(TEXT("Global remains enabled"), Subsystem->HasMappingContext(Global));
        for (int32 Frame = 0; Frame < HoldFrames; ++Frame) { Tick(); }
        TestEqual(TEXT("There is no early Completed before physical release"), Completed, PriorCompletions);
        Send(EKeys::R, IE_Released);
        Tick();
        TestEqual(TEXT("Release completes this Hold exactly once"), Completed, PriorCompletions + 1);
        TestEqual(TEXT("UI owner releases back to Gameplay"), F.Controller->GetControlMode(), ERPGControlMode::Gameplay);
        TestFalse(TEXT("Restoring Gameplay performs the normal engine flush"), F.Controller->IsInputKeyDown(EKeys::One));
        Send(EKeys::One, IE_Released);
        Tick();
    }
    TestEqual(TEXT("Each Hold opens exactly once"), Opened, 2);
    TestEqual(TEXT("ASC cancelled exactly once per UI entry"), CancelledPresses, 2);

    Send(EKeys::R, IE_Pressed);
    Tick();
    TestTrue(TEXT("An ordinary request is accepted"), F.UI->RequestUIControl(F.Controller));
    TestFalse(TEXT("An ordinary request still flushes engine keys on entry"), F.Controller->IsInputKeyDown(EKeys::R));
    F.UI->ReleaseUIControl(F.Controller);
    return true;
}

#endif
