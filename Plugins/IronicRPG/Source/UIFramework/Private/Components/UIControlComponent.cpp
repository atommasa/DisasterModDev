// Copyright Ironic Studio. All Rights Reserved.

#include "Components/UIControlComponent.h"

#include "Components/InputComponent.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Framework/Application/IInputProcessor.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Application/SlateUser.h"
#include "GameFramework/PlayerController.h"
#include "InputAction.h"
#include "Kismet/GameplayStatics.h"
#include "Layout/WidgetPath.h"
#include "RPGRootUILayout.h"
#include "Widgets/NavigationInterface.h"
#include "Widgets/SViewport.h"
#include "Widgets/UIWidgetStack.h"
#include "Widgets/WidgetBase.h"

namespace
{
    bool IsOverPlayerUI(FSlateApplication& App, const SViewport& Viewport, const URPGRootUILayout* RootLayout, FVector2D Position, int32 UserIndex)
    {
        if (!Viewport.GetTickSpaceGeometry().IsUnderLocation(Position))
        {
            return false;
        }
        const FWidgetPath Path = App.LocateWindowUnderMouse(Position, App.GetInteractiveTopLevelWindows(), false, UserIndex);
        const TSharedPtr<SWidget> Root = RootLayout ? RootLayout->GetCachedWidget() : nullptr;
        return Path.ContainsWidget(&Viewport) || (Root && Path.ContainsWidget(Root.Get()));
    }
}

class FUIWidgetMouseInputProcessor : public IInputProcessor
{
public:
    explicit FUIWidgetMouseInputProcessor(UUIControlComponent* InControl) : Control(InControl) {}

    void BlockReleasesForHeldButtons(const TSet<FKey>& PressedButtons)
    {
        BlockedButtons.Append(PressedButtons);
    }

    virtual void Tick(float, FSlateApplication&, TSharedRef<ICursor>) override
    {
        if (UUIControlComponent* UI = Control.Get(); UI && UI->bPendingMouseLeave)
        {
            UI->bPendingMouseLeave = false;
            if (UI->bMouseInputUIActive && !UI->IsWidgetMouseActive())
            {
                UI->ClearWidgetMouseHover();
            }
        }
    }

    virtual bool HandleKeyDownEvent(FSlateApplication& App, const FKeyEvent& Event) override
    {
        UUIControlComponent* UI = Control.Get();
        if (!UI || !UI->bPrefersWidgetMouse || !App.IsActive() || Event.GetKey().IsMouseButton() || UI->HasTaggedInputControl())
        {
            return false;
        }

        const APlayerController* PC = UI->GetOwningPlayerController();
        const ULocalPlayer* Player = PC ? PC->GetLocalPlayer() : nullptr;
        const TSharedPtr<const FSlateUser> User = Player ? Player->GetSlateUser() : nullptr;
        const TSharedPtr<SViewport> Viewport = Player && Player->ViewportClient ? Player->ViewportClient->GetGameViewportWidget() : nullptr;
        const TSharedPtr<SWidget> Root = UI->RootLayout ? UI->RootLayout->GetCachedWidget() : nullptr;
        if (!User || User->GetUserIndex() != Event.GetUserIndex() ||
            !((Viewport && User->IsWidgetInFocusPath(Viewport)) || (Root && User->IsWidgetInFocusPath(Root))))
        {
            return false;
        }

        const UEnhancedInputLocalPlayerSubsystem* Input = Player->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>();
        const FKey Key = Event.GetKey();
        if (Input && UI->CancelAction && Input->QueryKeysMappedToAction(UI->CancelAction).Contains(Key))
        {
            return false;
        }
        const EUINavigation Direction = App.GetNavigationDirectionFromKey(Event);
        // Tab can toggle a game menu. Only treat it as navigation when mapped to a UI action.
        const bool bDirectionalNavigation = Direction != EUINavigation::Invalid &&
            Direction != EUINavigation::Next && Direction != EUINavigation::Previous;
        if (bDirectionalNavigation ||
            (Input && UI->NavigateAction && Input->QueryKeysMappedToAction(UI->NavigateAction).Contains(Key)) ||
            (Input && UI->SwitchUIPageAction && Input->QueryKeysMappedToAction(UI->SwitchUIPageAction).Contains(Key)))
        {
            UI->HideWidgetMouse();
        }
        return false;
    }

    virtual bool HandleMouseMoveEvent(FSlateApplication& App, const FPointerEvent& Event) override
    {
        UUIControlComponent* UI = Control.Get();
        if (!IsHiddenPlayerMouse(App, Event))
        {
            return false;
        }

        const UWidgetBase* Page = UI->MousePage.Get();
        if (!Page || !Page->ShouldShowMouseCursor() || Event.GetCursorDelta().IsNearlyZero())
        {
            return true;
        }

        // Queued raw deltas and virtual-pointer moves must not re-enable a stationary hardware cursor.
        const TSharedPtr<ICursor> Cursor = App.GetPlatformCursor();
        if (UI->MousePositionAtKeyboardInput.IsSet() && (!Cursor ||
            Cursor->GetPosition() == UI->MousePositionAtKeyboardInput.GetValue() ||
            !Cursor->GetPosition().Equals(Event.GetScreenSpacePosition(), 1.0)))
        {
            return true;
        }

        if (UI->bPendingMouseLeave)
        {
            UI->bPendingMouseLeave = false;
            UI->ClearWidgetMouseHover();
            if (UI->MousePage.Get() != Page || !UI->bMouseInputUIActive)
            {
                return true;
            }
        }

        UI->MousePositionAtKeyboardInput.Reset();
        UI->bPrefersWidgetMouse = true;
        UI->UpdateMousePresentation();
        return false;
    }

    virtual bool HandleMouseButtonDownEvent(FSlateApplication& App, const FPointerEvent& Event) override
    {
        if (!IsHiddenPlayerMouse(App, Event))
        {
            if (IsMousePointer(App, Event))
            {
                BlockedButtons.Remove(Event.GetEffectingButton());
            }
            return false;
        }
        BlockedButtons.Add(Event.GetEffectingButton());
        return true;
    }

    virtual bool HandleMouseButtonDoubleClickEvent(FSlateApplication& App, const FPointerEvent& Event) override
    {
        return HandleMouseButtonDownEvent(App, Event);
    }

    virtual bool HandleMouseWheelOrGestureEvent(FSlateApplication& App, const FPointerEvent& Event, const FPointerEvent* Gesture) override
    {
        if (!IsHiddenPlayerMouse(App, Event))
        {
            return false;
        }
        if (!Gesture && !FMath::IsNearlyZero(Event.GetWheelDelta()))
        {
            Control->RouteMouseWheelWhileHidden(Event.GetWheelDelta());
        }
        return true;
    }

    virtual bool HandleMouseButtonUpEvent(FSlateApplication& App, const FPointerEvent& Event) override
    {
        const bool bBlockedPress = IsMousePointer(App, Event) && BlockedButtons.Remove(Event.GetEffectingButton()) > 0;
        if (!bBlockedPress && !IsHiddenPlayerMouse(App, Event))
        {
            return false;
        }
        // Slate normally releases native capture after routing the last button-up.
        if (App.GetPressedMouseButtons().IsEmpty())
        {
            App.GetPlatformApplication()->SetCapture(nullptr);
        }
        return true;
    }

private:
    static bool IsMousePointer(FSlateApplication& App, const FPointerEvent& Event)
    {
        return !Event.IsTouchEvent() && Event.GetPointerIndex() == FSlateApplication::CursorPointerIndex && Event.GetUserIndex() == App.GetUserIndexForMouse();
    }

    bool IsHiddenPlayerMouse(FSlateApplication& App, const FPointerEvent& Event) const
    {
        const UUIControlComponent* UI = Control.Get();
        if (!UI || !UI->bMouseInputUIActive || UI->IsWidgetMouseActive() || !App.IsActive() || !IsMousePointer(App, Event))
        {
            return false;
        }
        const APlayerController* PC = UI->GetOwningPlayerController();
        const ULocalPlayer* Player = PC ? PC->GetLocalPlayer() : nullptr;
        const TSharedPtr<const FSlateUser> User = Player ? Player->GetSlateUser() : nullptr;
        const TSharedPtr<SViewport> Viewport = Player && Player->ViewportClient ? Player->ViewportClient->GetGameViewportWidget() : nullptr;
        if (!User || User->GetUserIndex() != Event.GetUserIndex() || !Viewport)
        {
            return false;
        }
        if (User->HasCursorCapture())
        {
            const FWeakWidgetPath Capture = User->GetWeakCursorCapturePath();
            const TSharedPtr<SWidget> Root = UI->RootLayout ? UI->RootLayout->GetCachedWidget() : nullptr;
            return Capture.ContainsWidget(Viewport.Get()) || (Root && Capture.ContainsWidget(Root.Get()));
        }
        return IsOverPlayerUI(App, *Viewport, UI->RootLayout, Event.GetScreenSpacePosition(), Event.GetUserIndex());
    }

    TWeakObjectPtr<UUIControlComponent> Control;
    TSet<FKey> BlockedButtons;
};

UUIControlComponent::UUIControlComponent(const FObjectInitializer& ObjectInitializer)
    : Super(ObjectInitializer)
{
    PrimaryComponentTick.bCanEverTick = false;
    AllowedControlMode = ERPGControlMode::UI;
}

void UUIControlComponent::BeginPlay()
{
    Super::BeginPlay();

    if (Controller->GetLocalPlayer() && FSlateApplication::IsInitialized())
    {
        WidgetMouseInputProcessor = MakeShared<FUIWidgetMouseInputProcessor>(this);
        FSlateApplication::Get().RegisterInputPreProcessor(WidgetMouseInputProcessor, EInputPreProcessorType::PreGame);
    }

    if (bAutoInitializeRootLayout)
    {
        InitializeRootLayout();
    }

    if (bAutoInitializeGameplayHUD && GameplayHUDClass)
    {
        InitializeGameplayHUD();
    }

    OnControlModeChanged(static_cast<int32>(Controller->GetControlMode()));

    if (UEnhancedInputComponent* EnhancedInput = Cast<UEnhancedInputComponent>(Controller ? Controller->InputComponent : nullptr))
    {
        if (NavigateAction)
        {
            EnhancedInput->BindAction(NavigateAction, ETriggerEvent::Triggered, this, &UUIControlComponent::Navigate);
            EnhancedInput->BindAction(NavigateAction, ETriggerEvent::Completed, this, &UUIControlComponent::StopNavigate);
        }
        if (SwitchUIPageAction)
        {
            EnhancedInput->BindAction(SwitchUIPageAction, ETriggerEvent::Triggered, this, &UUIControlComponent::SwitchUIPage);
        }
        if (ConfirmAction)
        {
            EnhancedInput->BindAction(ConfirmAction, ETriggerEvent::Started, this, &UUIControlComponent::Confirm);
        }
        if (CancelAction)
        {
            EnhancedInput->BindAction(CancelAction, ETriggerEvent::Started, this, &UUIControlComponent::Cancel);
        }
    }
}

void UUIControlComponent::OnControlModeChanged(const int32& NewControlMode)
{
    Super::OnControlModeChanged(NewControlMode);
    // Mode changes and widget/source changes must apply the same cursor and viewport policy.
    RefreshInputState();
}

void UUIControlComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    bEndingUIControl = true;
    if (WidgetMouseInputProcessor && FSlateApplication::IsInitialized())
    {
        FSlateApplication::Get().UnregisterInputPreProcessor(WidgetMouseInputProcessor);
    }
    WidgetMouseInputProcessor.Reset();

    EndTaggedInputCapture();
    UIControlSources.Reset();
    if (!bApplyingUIControl) { RestoreControlMode(); }
    if (GameplayHUD)
    {
        if (!RootLayout || !RootLayout->DetachGameplayHUD(GameplayHUD))
        {
            GameplayHUD->RemoveFromParent();
        }

        GameplayHUD = nullptr;
    }

    if (RootLayout)
    {
        RootLayout->RemoveFromParent();
        RootLayout = nullptr;
    }

    RefreshInputState();
    Super::EndPlay(EndPlayReason);
}

void UUIControlComponent::Navigate(const FInputActionValue& Value)
{
    if (!CanDispatchMappedInput() || HasTaggedInputControl()) { return; }
    const FVector2D Input = Value.Get<FVector2D>();

    if (Input.IsNearlyZero())
    {
        StopNavigate(Value);
        return;
    }

    UWidgetBase* TopWidget = GetTopInteractiveWidget();
    if (!TopWidget || !TopWidget->Implements<UNavigationInterface>())
    {
        return;
    }

    HideWidgetMouse();
    if (GetTopInteractiveWidget() != TopWidget)
    {
        return;
    }

    /*
     * UI repeat timing must use real time rather than World / TimerManager time.
     * World timers stop while the game is paused, but FPlatformTime keeps advancing.
     */
    const double CurrentRealTime = FPlatformTime::Seconds();
    bCanNavigation = CurrentRealTime >= NextNavigationAllowedRealTime;

    if (!bCanNavigation)
    {
        return;
    }

    const EUINavigation Direction =
        FMath::Abs(Input.X) > FMath::Abs(Input.Y)
        ? (Input.X > 0.0f ? EUINavigation::Right : EUINavigation::Left)
        : (Input.Y > 0.0f ? EUINavigation::Up : EUINavigation::Down);

    /*
     * Important:
     * When the first input enters the NavigationWidget, bIsNavigating must be false.
     * This ensures that the boundary is closed by bAllowWrap.
     */
    Cast<INavigationInterface>(TopWidget)->Navigate(Direction);

    /*
     * The long-press repeated navigation only begins from the second Triggered.
     */
    bIsNavigating = true;

    const double Cooldown = FMath::Max(0.0, static_cast<double>(NavigationCooldown));

    NextNavigationAllowedRealTime = CurrentRealTime + Cooldown;

    bCanNavigation = Cooldown <= 0.0;
}

void UUIControlComponent::StopNavigate(const FInputActionValue& Value)
{
    bIsNavigating = false;
    bCanNavigation = true;
    NextNavigationAllowedRealTime = 0.0;
}

void UUIControlComponent::SwitchUIPage(const FInputActionValue& Value)
{
    if (!CanDispatchMappedInput() || IsExclusiveMenuOnStack() || HasTaggedInputControl()) { return; }
    const float DirectionValue = Value.Get<float>();
    if (FMath::IsNearlyZero(DirectionValue))
    {
        return;
    }

    UWidgetBase* Page = GetTopInteractiveWidget();
    if (Page && Page->HandlesPageSwitchInput())
    {
        HideWidgetMouse();
        if (GetTopInteractiveWidget() == Page)
        {
            Page->HandlePageSwitchInput(DirectionValue > 0.0f ? EUINavigation::Right : EUINavigation::Left);
        }
    }
}

void UUIControlComponent::Confirm()
{
    if (!CanDispatchMappedInput() || HasTaggedInputControl()) { return; }
    if (UWidgetBase* TopWidget = GetTopInteractiveWidget())
    {
        TopWidget->Confirm();
        HideWidgetMouseIfPageStillStacked(TopWidget);
    }
}

void UUIControlComponent::Cancel()
{
    if (!CanDispatchMappedInput() || IsExclusiveMenuOnStack() || HasTaggedInputControl()) { return; }
    if (UWidgetBase* TopWidget = GetTopInteractiveWidget())
    {
        TopWidget->Cancel();
        HideWidgetMouseIfPageStillStacked(TopWidget);
    }
}

bool UUIControlComponent::InitializeRootLayout()
{
    if (RootLayout)
    {
        return true;
    }

    APlayerController* PlayerController = GetOwningPlayerController();
    if (!PlayerController || !PlayerController->IsLocalController() || !RootLayoutClass)
    {
        UE_LOG(LogTemp, Warning, TEXT("UIControlComponent could not create RootLayout. Check owning local controller and RootLayoutClass."));
        return false;
    }

    RootLayout = CreateWidget<URPGRootUILayout>(PlayerController, RootLayoutClass);
    if (!RootLayout)
    {
        UE_LOG(LogTemp, Error, TEXT("UIControlComponent failed to create RootLayout."));
        return false;
    }

    RootLayout->AddToPlayerScreen(RootLayoutZOrder);
    RefreshInputState();
    return true;
}

UWidgetBase* UUIControlComponent::PushWidget(ERPGUILayer Layer, TSubclassOf<UWidgetBase> WidgetClass, const FRPGUIOpenArgs& Args,
    bool bClosePreviousWidget, FGameplayTag MenuAuthorityTag)
{
    return PushWidgetInternal(Layer, WidgetClass, Args, bClosePreviousWidget, MenuAuthorityTag);
}

bool UUIControlComponent::BeginExclusiveMenu(FGuid RequestId, FGameplayTag AuthorityTag)
{
    auto* Player = Cast<ARPGPlayerController>(GetOwner());
    if (bEndingUIControl || !RequestId.IsValid() || !AuthorityTag.IsValid() || !Player || !Player->IsLocalController()) { return false; }
    if (ExclusiveMenuRequestId.IsValid()) { return ExclusiveMenuRequestId == RequestId && ExclusiveMenuAuthorityTag == AuthorityTag; }

    ExclusiveMenuRequestId = RequestId;
    ExclusiveMenuAuthorityTag = AuthorityTag;
    if (!Player->SetExclusiveControlMode(RequestId, ERPGControlMode::None))
    {
        ExclusiveMenuRequestId.Invalidate();
        ExclusiveMenuAuthorityTag = {};
        return false;
    }
    EndTaggedInputCapture();
    return ExclusiveMenuRequestId == RequestId;
}

UWidgetBase* UUIControlComponent::PushExclusiveMenu(FGuid RequestId, TSubclassOf<UWidgetBase> WidgetClass, const FRPGUIOpenArgs& Args)
{
    if (!RequestId.IsValid() || RequestId != ExclusiveMenuRequestId) { return nullptr; }
    return PushWidgetInternal(ERPGUILayer::Menu, WidgetClass, Args, true, ExclusiveMenuAuthorityTag, RequestId);
}

void UUIControlComponent::SetExclusiveMenuInputEnabled(FGuid RequestId, bool bEnabled)
{
    if (!RequestId.IsValid() || RequestId != ExclusiveMenuRequestId) { return; }
    if (auto* Player = Cast<ARPGPlayerController>(GetOwner()))
    {
        Player->SetExclusiveControlMode(RequestId, bEnabled && IsExclusiveMenuOnStack() ? ERPGControlMode::UI : ERPGControlMode::None);
    }
}

bool UUIControlComponent::IsExclusiveMenuOnStack() const
{
    return ExclusiveMenuRequestId.IsValid() && GetMenuAuthorityTag() == ExclusiveMenuAuthorityTag;
}

void UUIControlComponent::HideExclusiveMenu(FGuid RequestId)
{
    if (RequestId != ExclusiveMenuRequestId || !IsExclusiveMenuOnStack()) { return; }
    if (UUIWidgetStack* Stack = GetStackForLayer(ERPGUILayer::Menu))
    {
        Stack->RemoveWidget(GetMenuAuthorityWidget());
        RefreshInputState();
    }
}

void UUIControlComponent::EndExclusiveMenu(FGuid RequestId, ERPGControlMode NextMode)
{
    if (!RequestId.IsValid() || RequestId != ExclusiveMenuRequestId) { return; }

    HideExclusiveMenu(RequestId);
    ExclusiveMenuRequestId.Invalidate();
    ExclusiveMenuAuthorityTag = {};
    if (auto* Player = Cast<ARPGPlayerController>(GetOwner())) { Player->ReleaseExclusiveControl(RequestId, NextMode); }
    RefreshInputState();
}

UWidgetBase* UUIControlComponent::PushWidgetInternal(ERPGUILayer Layer, TSubclassOf<UWidgetBase> WidgetClass, const FRPGUIOpenArgs& Args,
    bool bClosePreviousWidget, FGameplayTag MenuAuthorityTag, FGuid RequestId)
{
    if (RequestId != ExclusiveMenuRequestId) { return nullptr; }
    if (MenuAuthorityTag.IsValid() && (Layer != ERPGUILayer::Menu || GetMenuAuthorityTag().IsValid()))
    {
        return nullptr;
    }

    if (!WidgetClass)
    {
        UE_LOG(LogTemp, Error, TEXT("PushWidget failed: WidgetClass is null."));
        return nullptr;
    }

    if (!InitializeRootLayout())
    {
        UE_LOG(LogTemp, Error, TEXT("PushWidget failed: RootLayout was not initialized."));
        return nullptr;
    }

    UUIWidgetStack* Stack = GetStackForLayer(Layer);
    APlayerController* PlayerController = GetOwningPlayerController();

    if (!Stack)
    {
        UE_LOG(
            LogTemp,
            Error,
            TEXT("PushWidget failed: No stack for layer %s."),
            *UEnum::GetValueAsString(Layer)
        );

        return nullptr;
    }

    if (!PlayerController)
    {
        UE_LOG(LogTemp, Error, TEXT("PushWidget failed: PlayerController is null."));
        return nullptr;
    }

    UWidgetBase* NewWidget = CreateWidget<UWidgetBase>(
        PlayerController,
        WidgetClass
    );

    if (!NewWidget)
    {
        UE_LOG(
            LogTemp,
            Error,
            TEXT("PushWidget failed: CreateWidget failed for %s."),
            *GetNameSafe(WidgetClass)
        );

        return nullptr;
    }

    UE_LOG(
        LogTemp,
        Warning,
        TEXT("PushWidget created | Layer=%s | Stack=%s | Widget=%s | RootWidget=%s"),
        *UEnum::GetValueAsString(Layer),
        *GetNameSafe(Stack),
        *GetNameSafe(NewWidget),
        *GetNameSafe(NewWidget->GetRootWidget())
    );

    if (RequestId != ExclusiveMenuRequestId) { return nullptr; }
    NewWidget->UIControlComponent = this;
    if (!Stack->PushWidgetInternal(NewWidget, bClosePreviousWidget, MenuAuthorityTag))
    {
        UE_LOG(
            LogTemp,
            Error,
            TEXT("PushWidget failed: Stack rejected %s."),
            *GetNameSafe(NewWidget)
        );

        return nullptr;
    }

    // Widget construction can enter a modal flow before the stack accepts this page.
    if (RequestId != ExclusiveMenuRequestId)
    {
        Stack->RemoveWidget(NewWidget);
        RefreshInputState();
        return nullptr;
    }
    if (Stack->ContainsWidget(NewWidget))
    {
        NewWidget->InitializeWidget(Args);
    }

    RefreshInputState();

    return Stack->ContainsWidget(NewWidget) ? NewWidget : nullptr;
}

void UUIControlComponent::RemoveWidget(ERPGUILayer Layer, UWidgetBase* Widget)
{
    if (Layer == ERPGUILayer::Menu && IsExclusiveMenuOnStack() && Widget == GetMenuAuthorityWidget()) { return; }
    if (UUIWidgetStack* Stack = GetStackForLayer(Layer))
    {
        if (Stack->RemoveWidget(Widget))
        {
            RefreshInputState();
        }
    }
}

void UUIControlComponent::CloseTopWidget(ERPGUILayer Layer)
{
    if (Layer == ERPGUILayer::Menu && IsExclusiveMenuOnStack()) { return; }
    if (UUIWidgetStack* Stack = GetStackForLayer(Layer))
    {
        Stack->PopWidget();
        RefreshInputState();
    }
}

void UUIControlComponent::CloseTopInteractiveWidget()
{
    for (const ERPGUILayer Layer : { ERPGUILayer::System, ERPGUILayer::Modal, ERPGUILayer::Menu })
    {
        if (UUIWidgetStack* Stack = GetStackForLayer(Layer); Stack && !Stack->IsEmpty())
        {
            CloseTopWidget(Layer);
            return;
        }
    }
}

bool UUIControlComponent::CloseAllWidgetsInLayer(ERPGUILayer Layer)
{
    if (Layer == ERPGUILayer::Menu && IsExclusiveMenuOnStack()) { return false; }
    UUIWidgetStack* Stack = GetStackForLayer(Layer);
    if (!Stack)
    {
        return false;
    }

    Stack->ClearWidgets();
    RefreshInputState();
    return true;
}

bool UUIControlComponent::PopToWidget(ERPGUILayer Layer, UWidgetBase* WidgetInstance)
{
    if (Layer == ERPGUILayer::Menu && IsExclusiveMenuOnStack() && WidgetInstance != GetMenuAuthorityWidget()) { return false; }
    UUIWidgetStack* Stack = GetStackForLayer(Layer);
    if (!Stack || !Stack->PopToWidget(WidgetInstance))
    {
        return false;
    }

    RefreshInputState();
    return true;
}

void UUIControlComponent::ClearLayer(ERPGUILayer Layer)
{
    CloseAllWidgetsInLayer(Layer);
}

void UUIControlComponent::CloseAllMenus()
{
    ClearLayer(ERPGUILayer::Modal);
    ClearLayer(ERPGUILayer::Menu);
}

bool UUIControlComponent::InitializeGameplayHUD()
{
    if (IsValid(GameplayHUD))
    {
        return true;
    }

    GameplayHUD = nullptr;

    if (!GameplayHUDClass)
    {
        UE_LOG(LogTemp, Warning, TEXT("UIControlComponent could not create GameplayHUD because GameplayHUDClass is null."));
        return false;
    }

    if (!InitializeRootLayout())
    {
        return false;
    }

    APlayerController* PlayerController = GetOwningPlayerController();
    if (!PlayerController || !PlayerController->IsLocalController())
    {
        UE_LOG(LogTemp, Warning, TEXT("UIControlComponent can only create GameplayHUD for a local PlayerController."));
        return false;
    }

    UUserWidget* NewGameplayHUD = CreateWidget<UUserWidget>(
        PlayerController,
        GameplayHUDClass);
    if (!NewGameplayHUD)
    {
        UE_LOG(
            LogTemp,
            Error,
            TEXT("UIControlComponent failed to create GameplayHUD of class %s."),
            *GetNameSafe(GameplayHUDClass));
        return false;
    }

    if (!RootLayout->AttachGameplayHUD(NewGameplayHUD))
    {
        UE_LOG(LogTemp, Error, TEXT("UIControlComponent failed to attach GameplayHUD to RootLayout."));
        return false;
    }

    GameplayHUD = NewGameplayHUD;
    GameplayHUD->SetVisibility(ESlateVisibility::Collapsed);
    return true;
}

void UUIControlComponent::SetGameplayHUDVisibility(
    ESlateVisibility InVisibility)
{
    if (!GameplayHUD && !InitializeGameplayHUD())
    {
        return;
    }

    GameplayHUD->SetVisibility(InVisibility);
}

void UUIControlComponent::SetHUDWidgetVisibility(ESlateVisibility InVisibility)
{
    SetGameplayHUDVisibility(InVisibility);
}

bool UUIControlComponent::RequestUIControl(UObject* Source)
{
    return RequestUIControlInternal(Source, false);
}

bool UUIControlComponent::RequestUIControlPreservingPressedKeys(UObject* Source)
{
    return RequestUIControlInternal(Source, true);
}

bool UUIControlComponent::RequestUIControlInternal(UObject* Source, bool bPreservePressedKeys)
{
    ARPGPlayerController* PlayerController = Cast<ARPGPlayerController>(GetOwner());
    if (bEndingUIControl || ExclusiveMenuRequestId.IsValid() || !IsValid(Source) || !IsValid(PlayerController) || !PlayerController->IsLocalController())
    {
        return false;
    }
    if (UIControlSources.Contains(Source)) { return true; }
    const bool bFirstSource = UIControlSources.IsEmpty() && !bApplyingUIControl;
    UIControlSources.Add(Source);
    if (bFirstSource)
    {
        PreviousControlMode = PlayerController->GetControlMode();
        RequestedControlModeRevision = PlayerController->GetControlModeRevision() + 1;
        TGuardValue<bool> ApplyingGuard(bApplyingUIControl, true);
        if (bPreservePressedKeys) { PlayerController->SetUIControlModePreservingPressedKeys(); }
        else { PlayerController->SetControlMode(ERPGControlMode::UI); }
    }
    // Restore after the mode broadcast returns, so its remaining listeners cannot apply stale UI input mappings.
    if (!UIControlSources.Contains(Source))
    {
        if (UIControlSources.IsEmpty()) { RestoreControlMode(); }
        return false;
    }
    RefreshInputState();
    return UIControlSources.Contains(Source);
}

void UUIControlComponent::ReleaseUIControl(UObject* Source)
{
    if (Source && UIControlSources.Remove(Source) > 0 && UIControlSources.IsEmpty() && !bApplyingUIControl) { RestoreControlMode(); }
}

bool UUIControlComponent::HasOwnedUIControl() const
{
    const ARPGPlayerController* PlayerController = Cast<ARPGPlayerController>(GetOwner());
    return !UIControlSources.IsEmpty() && IsValid(PlayerController) && PlayerController->GetControlMode() == ERPGControlMode::UI &&
        PlayerController->GetControlModeRevision() == RequestedControlModeRevision;
}

void UUIControlComponent::RestoreControlMode()
{
    ARPGPlayerController* PlayerController = Cast<ARPGPlayerController>(GetOwner());
    const uint64 Revision = RequestedControlModeRevision;
    RequestedControlModeRevision = 0;
    if (Revision && IsValid(PlayerController) && !PlayerController->IsActorBeingDestroyed() &&
        PlayerController->GetControlModeRevision() == Revision && PlayerController->GetControlMode() == ERPGControlMode::UI)
    {
        PlayerController->SetControlMode(PreviousControlMode);
    }
    if (!bEndingUIControl) { RefreshInputState(); }
}

bool UUIControlComponent::IsGameplayInputBlocked() const
{
    return HasAnyActiveBlockingWidget();
}

UWidgetBase* UUIControlComponent::GetTopWidget(ERPGUILayer Layer) const
{
    if (const UUIWidgetStack* Stack = GetStackForLayer(Layer))
    {
        return Stack->GetTopWidget();
    }

    return nullptr;
}

UWidgetBase* UUIControlComponent::GetTopInteractiveWidget() const
{
    if (UWidgetBase* System = GetTopWidget(ERPGUILayer::System))
    {
        return System;
    }

    if (UWidgetBase* Modal = GetTopWidget(ERPGUILayer::Modal))
    {
        return Modal;
    }

    return GetTopWidget(ERPGUILayer::Menu);
}

FGameplayTag UUIControlComponent::GetMenuAuthorityTag() const
{
    FGameplayTag MenuAuthorityTag;
    if (const UUIWidgetStack* Stack = GetStackForLayer(ERPGUILayer::Menu))
    {
        Stack->GetMenuAuthorityWidget(MenuAuthorityTag);
    }
    return MenuAuthorityTag;
}

UWidgetBase* UUIControlComponent::GetMenuAuthorityWidget() const
{
    const UUIWidgetStack* Stack = GetStackForLayer(ERPGUILayer::Menu);
    FGameplayTag MenuAuthorityTag;
    return Stack ? Stack->GetMenuAuthorityWidget(MenuAuthorityTag) : nullptr;
}

bool UUIControlComponent::HasMenuAuthorityTag(FGameplayTag MenuAuthorityTag) const
{
    return MenuAuthorityTag.IsValid() && GetMenuAuthorityTag() == MenuAuthorityTag;
}

bool UUIControlComponent::CanUseMenuShortcut(FGameplayTag MenuAuthorityTag) const
{
    if (ExclusiveMenuRequestId.IsValid() || !MenuAuthorityTag.IsValid())
    {
        return false;
    }

    const UUIWidgetStack* Stack = GetStackForLayer(ERPGUILayer::Menu);
    FGameplayTag ActiveTag;
    const UWidgetBase* Authority = Stack ? Stack->GetMenuAuthorityWidget(ActiveTag) : nullptr;
    return !Authority || (ActiveTag == MenuAuthorityTag && Authority == GetTopInteractiveWidget() && Authority->IsVisible());
}

void UUIControlComponent::AddUIControlTag(FGameplayTag NewTag)
{
    if (!NewTag.IsValid())
    {
        return;
    }

    UIControlTags.AddTag(NewTag);
}

void UUIControlComponent::RemoveUIControlTag(FGameplayTag RemoveTag)
{
    UIControlTags.RemoveTag(RemoveTag);
}

bool UUIControlComponent::HasUIControlTag(FGameplayTag InTag, bool bExact) const
{
    return bExact ? UIControlTags.HasTagExact(InTag) : UIControlTags.HasTag(InTag);
}

APlayerController* UUIControlComponent::GetOwningPlayerController() const
{
    return Cast<APlayerController>(GetOwner());
}

UUIWidgetStack* UUIControlComponent::GetStackForLayer(ERPGUILayer Layer) const
{
    return RootLayout ? RootLayout->GetStackForLayer(Layer) : nullptr;
}

void UUIControlComponent::RefreshInputState()
{
    if (!IsTaggedInputCaptureActive(TaggedCaptureHandle)) { CancelTaggedInputPresses(); }
    APlayerController* PlayerController = GetOwningPlayerController();
    if (!PlayerController)
    {
        return;
    }

    const bool bBlockGameplay = HasAnyActiveBlockingWidget();
    RefreshMousePage();

    if (bMouseInputUIActive)
    {
        FInputModeGameAndUI InputMode;
        InputMode.SetHideCursorDuringCapture(false);
        InputMode.SetLockMouseToViewportBehavior(EMouseLockMode::DoNotLock);
        PlayerController->SetInputMode(InputMode);
    }
    else
    {
        FInputModeGameOnly InputMode;
        PlayerController->SetInputMode(InputMode);
    }

    OnGameplayInputBlockChanged.Broadcast(bBlockGameplay);
}

void UUIControlComponent::RefreshMousePage()
{
    UWidgetBase* TopWidget = GetTopInteractiveWidget();
    const ARPGPlayerController* RPGController = Cast<ARPGPlayerController>(GetOwner());
    const bool bUIActive = TopWidget || (RPGController && RPGController->GetControlMode() == ERPGControlMode::UI);
    const bool bPageChanged = MousePage.Get() != TopWidget || bMouseInputUIActive != bUIActive;
    bMouseInputUIActive = bUIActive;
    MousePage = TopWidget;
    if (!TopWidget)
    {
        // A new stack starts in keyboard mode even if UI control outlasts the last page.
        bPrefersWidgetMouse = false;
        MousePositionAtKeyboardInput.Reset();
    }
    UpdateMousePresentation(bPageChanged);
    if (bPageChanged && bUIActive && !IsWidgetMouseActive())
    {
        ClearWidgetMouseHover();
    }
}

bool UUIControlComponent::IsWidgetMouseActive() const
{
    const UWidgetBase* Page = MousePage.Get();
    return bPrefersWidgetMouse && Page && Page->ShouldShowMouseCursor();
}

void UUIControlComponent::RouteMouseWheelWhileHidden(float WheelDelta)
{
    if (UWidgetBase* Page = MousePage.Get(); Page && !HasTaggedInputControl())
    {
        Page->HandleMouseWheelWhileHidden(WheelDelta);
    }
}

void UUIControlComponent::HideWidgetMouseIfPageStillStacked(const UWidgetBase* Page)
{
    const UUIWidgetStack* Stack = IsValid(Page) ? Cast<UUIWidgetStack>(Page->GetParent()) : nullptr;
    if (Stack && Stack->ContainsWidget(Page))
    {
        HideWidgetMouse();
    }
}

void UUIControlComponent::HideWidgetMouse()
{
    if (!bPrefersWidgetMouse)
    {
        return;
    }

    bPrefersWidgetMouse = false;
    if (FSlateApplication::IsInitialized())
    {
        if (const TSharedPtr<ICursor> Cursor = FSlateApplication::Get().GetPlatformCursor())
        {
            MousePositionAtKeyboardInput = Cursor->GetPosition();
        }
    }
    UpdateMousePresentation();

    ClearWidgetMouseHover();
}

bool UUIControlComponent::BlockMouseEnterWhileHidden(const FPointerEvent& Event)
{
    if (!bMouseInputUIActive || IsWidgetMouseActive() || !RootLayout)
    {
        return false;
    }

    const FWidgetPath* EventPath = Event.GetEventPath();
    const TSharedPtr<SWidget> Root = RootLayout->GetCachedWidget();
    if (!EventPath || !Root || !EventPath->ContainsWidget(Root.Get()))
    {
        return false;
    }

    // Synthetic moves can still hit the previous frame's widgets before the shield paints.
    bPendingMouseLeave = true;
    return true;
}

void UUIControlComponent::ClearWidgetMouseHover()
{
    if (!RootLayout || !FSlateApplication::IsInitialized())
    {
        return;
    }

    FSlateApplication& App = FSlateApplication::Get();
    if (App.IsProcessingInput())
    {
        bPendingMouseLeave = true;
        return;
    }
    const TSharedPtr<SWidget> Root = RootLayout->GetCachedWidget();
    const TSharedPtr<FSlateUser> User = App.GetUser(App.GetUserIndexForMouse());
    if (!Root || !User)
    {
        return;
    }

    const uint32 PointerIndex = FSlateApplication::CursorPointerIndex;
    const FWeakWidgetPath PreviousPath = User->GetLastWidgetsUnderPointer(PointerIndex);
    if (PreviousPath.ContainsWidget(Root.Get()))
    {
        // Clear mouse hover before the navigation action applies its own selection feedback.
        FWidgetPath RootPath;
        if (App.GeneratePathToWidgetUnchecked(Root.ToSharedRef(), RootPath))
        {
            // Pointer routing requires one pointer-position entry per arranged widget.
            TArray<FWidgetAndPointer> PointerPath;
            PointerPath.Reserve(RootPath.Widgets.Num());
            for (int32 Index = 0; Index < RootPath.Widgets.Num(); ++Index)
            {
                PointerPath.Emplace(RootPath.Widgets[Index]);
            }

            const FVector2D Position = User->GetCursorPosition();
            const FPointerEvent Event(User->GetUserIndex(), PointerIndex, Position, Position, App.GetPressedMouseButtons(),
                EKeys::Invalid, 0.0f, App.GetModifierKeys());
            App.RoutePointerMoveEvent(FWidgetPath(PointerPath), Event, true);
        }
    }
}

void UUIControlComponent::UpdateMousePresentation(bool bPageChanged)
{
    APlayerController* PC = GetOwningPlayerController();
    if (!PC || !PC->IsLocalController())
    {
        return;
    }

    const bool bShowCursor = IsWidgetMouseActive();
    PC->SetShowMouseCursor(bShowCursor);

    if (RootLayout)
    {
        RootLayout->SetMouseInputBlocked(bMouseInputUIActive && !bShowCursor);
    }

    if (FSlateApplication::IsInitialized())
    {
        FSlateApplication& App = FSlateApplication::Get();
        if (bMouseInputUIActive && App.IsActive() && PC->GetLocalPlayer())
        {
            ULocalPlayer* Player = PC->GetLocalPlayer();
            const TSharedPtr<FSlateUser> User = Player->GetSlateUser();
            const TSharedPtr<SViewport> Viewport = Player->ViewportClient ? Player->ViewportClient->GetGameViewportWidget() : nullptr;
            if (User && User->GetUserIndex() == App.GetUserIndexForMouse() && Viewport)
            {
                const TSharedPtr<SWidget> Root = RootLayout ? RootLayout->GetCachedWidget() : nullptr;
                const bool bHasRootCapture = Root && User->GetWeakCursorCapturePath().ContainsWidget(Root.Get());
                if (bPageChanged && WidgetMouseInputProcessor && !App.GetPressedMouseButtons().IsEmpty() &&
                    (bHasRootCapture || IsOverPlayerUI(App, *Viewport, RootLayout, App.GetCursorPos(), User->GetUserIndex())))
                {
                    // A click that opens a page on mouse-down must not release on a different page.
                    StaticCastSharedPtr<FUIWidgetMouseInputProcessor>(WidgetMouseInputProcessor)->BlockReleasesForHeldButtons(App.GetPressedMouseButtons());
                }
                if ((bPageChanged || !bShowCursor) && bHasRootCapture)
                {
                    // A pressed button on the previous page must not receive a later mouse-up.
                    User->ReleaseCursorCapture();
                }
                if (!bShowCursor && (User->DoesWidgetHaveCursorCapture(Viewport) ||
                    IsOverPlayerUI(App, *Viewport, RootLayout, App.GetCursorPos(), User->GetUserIndex())))
                {
                    App.ProcessCursorReply(FCursorReply::Cursor(EMouseCursor::None));
                }
            }
        }
        App.OnCursorSet();
    }
}

bool UUIControlComponent::HasAnyActiveBlockingWidget() const
{
    if (ExclusiveMenuRequestId.IsValid() || HasOwnedUIControl()) { return true; }
    for (const ERPGUILayer Layer : { ERPGUILayer::Menu, ERPGUILayer::Modal, ERPGUILayer::System })
    {
        if (const UWidgetBase* Widget = GetTopWidget(Layer); Widget && Widget->ShouldBlockGameplayInput())
        {
            return true;
        }
    }

    return false;
}
