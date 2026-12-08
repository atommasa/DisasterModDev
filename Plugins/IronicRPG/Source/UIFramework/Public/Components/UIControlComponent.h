// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Controllers/BaseControlComponent.h"
#include "UIDataTypes.h"
#include "Input/TaggedInputCapture.h"
#include "UIControlComponent.generated.h"

class APlayerController;
struct FInputActionValue;
class UInputAction;
class UUserWidget;
class UWidgetBase;
class URPGRootUILayout;
class UUIWidgetStack;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FRPGGameplayInputBlockChanged, bool, bBlocked);

/**
 * Central owner of UI Enhanced Input and Root Layout lifecycle.
 *
 * This component intentionally does not use CommonUI input routing.  It
 * preserves the old UIControlComponent model: InputActions are bound once
 * here, then sent to the top page of System > Modal > Menu.
 */
UCLASS(meta = (BlueprintSpawnableComponent))
class UIFRAMEWORK_API UUIControlComponent : public UBaseControlComponent
{
    GENERATED_BODY()

protected:
    UUIControlComponent(const FObjectInitializer& ObjectInitializer);

    virtual void BeginPlay() override;
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
    virtual void OnControlModeChanged(const int32& NewControlMode) override;
    virtual bool AllowsExclusiveUIInput() const override { return true; }

public:
    UFUNCTION(BlueprintCallable, Category = "UIControl")
    void Navigate(const FInputActionValue& Value);

    UFUNCTION(BlueprintCallable, Category = "UIControl")
    void StopNavigate(const FInputActionValue& Value);

    UFUNCTION(BlueprintCallable, Category = "UIControl")
    void SwitchUIPage(const FInputActionValue& Value);

    UFUNCTION(BlueprintCallable, Category = "UIControl")
    void Confirm();

    UFUNCTION(BlueprintCallable, Category = "UIControl")
    void Cancel();

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "UIControl")
    float NavigationCooldown = 0.15f;

    UPROPERTY(BlueprintReadOnly, Category = "UIControl")
    bool bCanNavigation = true;

    UPROPERTY(BlueprintReadOnly, Category = "UIControl")
    bool bIsNavigating = false;

public:
    UFUNCTION(BlueprintCallable, Category = "RPG|UI")
    bool InitializeRootLayout();

    /**
     * Adds a page to a UI layer. A valid MenuAuthorityTag claims the Menu
     * shortcut slot until the page is removed. Other pages may omit the tag.
     * When bClosePreviousWidget is false, existing pages keep their visibility.
     */
    UFUNCTION(BlueprintCallable, Category = "RPG|UI", meta=(AutoCreateRefTerm = "Args", DeterminesOutputType = "WidgetClass"))
    UWidgetBase* PushWidget(ERPGUILayer Layer, TSubclassOf<UWidgetBase> WidgetClass, const FRPGUIOpenArgs& Args,
        bool bClosePreviousWidget = true, FGameplayTag MenuAuthorityTag = FGameplayTag());

    /** Reserves future pushes and control until the caller releases this exact request. */
    bool BeginExclusiveMenu(FGuid RequestId, FGameplayTag AuthorityTag);
    UWidgetBase* PushExclusiveMenu(FGuid RequestId, TSubclassOf<UWidgetBase> WidgetClass, const FRPGUIOpenArgs& Args);
    void SetExclusiveMenuInputEnabled(FGuid RequestId, bool bEnabled);
    void HideExclusiveMenu(FGuid RequestId);
    void EndExclusiveMenu(FGuid RequestId, ERPGControlMode NextMode);

    UFUNCTION(BlueprintCallable, Category = "RPG|UI")
    void RemoveWidget(ERPGUILayer Layer, UWidgetBase* Widget);

    UFUNCTION(BlueprintCallable, Category = "RPG|UI")
    void CloseTopWidget(ERPGUILayer Layer);

    UFUNCTION(BlueprintCallable, Category = "RPG|UI")
    void CloseTopInteractiveWidget();

    /** Closes every widget in the selected layer. Returns false when the layer stack is unavailable. */
    UFUNCTION(BlueprintCallable, Category = "RPG|UI")
    bool CloseAllWidgetsInLayer(ERPGUILayer Layer);

    /**
     * Closes widgets from the top of the selected layer until WidgetInstance
     * becomes the top widget. Returns false and does nothing when WidgetInstance
     * is not in that layer.
     */
    UFUNCTION(BlueprintCallable, Category = "RPG|UI")
    bool PopToWidget(ERPGUILayer Layer, UWidgetBase* WidgetInstance);

    // Compatibility wrapper for existing Blueprints.
    UFUNCTION(BlueprintCallable, Category = "RPG|UI")
    void ClearLayer(ERPGUILayer Layer);

    UFUNCTION(BlueprintCallable, Category = "RPG|UI")
    void CloseAllMenus();

    /**
     * Creates the single Gameplay HUD owned by this component. Safe to call
     * repeatedly; an existing HUD is returned through GetGameplayHUD().
     */
    UFUNCTION(BlueprintCallable, Category = "RPG|UI|HUD")
    bool InitializeGameplayHUD();

    UFUNCTION(BlueprintPure, Category = "RPG|UI|HUD")
    UUserWidget* GetGameplayHUD() const { return GameplayHUD; }

    UFUNCTION(BlueprintCallable, Category = "RPG|UI|HUD")
    void SetGameplayHUDVisibility(ESlateVisibility InVisibility);

    // Compatibility wrapper for existing Blueprints.
    UFUNCTION(BlueprintCallable, Category = "RPG|UI")
    void SetHUDWidgetVisibility(ESlateVisibility InVisibility);

    // Owns only its mapping context and captures fresh digital edges before Slate widgets or gameplay bindings.
    FGuid AcquireTaggedInputCapture(UObject* Source, UWidgetBase* Page, const FTaggedInputCaptureSettings& Settings,
        FOnCapturedInputTag Callback, FString& Diagnostic);
    FGuid AcquireTaggedInputCapture(UObject* Source, UWidgetBase* Page, const FTaggedInputCaptureSettings& Settings,
        FOnCapturedInputEvent Callback, FString& Diagnostic);
    void ReleaseTaggedInputCapture(FGuid Handle);
    bool IsTaggedInputCaptureValid(FGuid Handle) const;
    bool IsTaggedInputCaptureActive(FGuid Handle) const;
    TArray<FKey> GetCapturedInputKeys(FGuid Handle, FGameplayTag Tag) const;
    // Adapter entry point. Source must be the captured page; null observes held state and cancels accepted presses on focus loss.
    bool RouteTaggedCaptureKey(UWidgetBase* Source, FKey Key, bool bPressed, bool bRepeat = false, bool bOwnsFocus = true);

    // Sources share a temporary UI control mode. The last release restores the previous mode if still owned.
    UFUNCTION(BlueprintCallable, Category = "RPG|UI|Input")
    bool RequestUIControl(UObject* Source);

    // Keeps Enhanced Input key state when entering UI. Gameplay input cancellation still runs.
    UFUNCTION(BlueprintCallable, Category = "RPG|UI|Input")
    bool RequestUIControlPreservingPressedKeys(UObject* Source);

    UFUNCTION(BlueprintCallable, Category = "RPG|UI|Input")
    void ReleaseUIControl(UObject* Source);

    UFUNCTION(BlueprintPure, Category = "RPG|UI")
    bool IsGameplayInputBlocked() const;

    UFUNCTION(BlueprintPure, Category = "RPG|UI")
    URPGRootUILayout* GetRootLayout() const { return RootLayout; }

    UFUNCTION(BlueprintPure, Category = "RPG|UI")
    UWidgetBase* GetTopWidget(ERPGUILayer Layer) const;

    UFUNCTION(BlueprintPure, Category = "RPG|UI")
    UWidgetBase* GetTopInteractiveWidget() const;

    /** Exact identity of the Menu shortcut owner, including while it is covered. */
    UFUNCTION(BlueprintPure, Category = "RPG|UI|Menu")
    FGameplayTag GetMenuAuthorityTag() const;

    UFUNCTION(BlueprintPure, Category = "RPG|UI|Menu")
    UWidgetBase* GetMenuAuthorityWidget() const;

    UFUNCTION(BlueprintPure, Category = "RPG|UI|Menu")
    bool HasMenuAuthorityTag(FGameplayTag MenuAuthorityTag) const;

    /** An empty slot can open; an occupied slot can toggle only its own foreground page. */
    UFUNCTION(BlueprintPure, Category = "RPG|UI|Menu")
    bool CanUseMenuShortcut(FGameplayTag MenuAuthorityTag) const;

    UFUNCTION(BlueprintCallable, Category = "RPG|UI")
    void AddUIControlTag(FGameplayTag NewTag);

    UFUNCTION(BlueprintCallable, Category = "RPG|UI")
    void RemoveUIControlTag(FGameplayTag RemoveTag);

    UFUNCTION(BlueprintPure, Category = "RPG|UI")
    bool HasUIControlTag(FGameplayTag InTag, bool bExact = true) const;

    UPROPERTY(BlueprintAssignable, Category = "RPG|UI")
    FRPGGameplayInputBlockChanged OnGameplayInputBlockChanged;

protected:
    UPROPERTY(EditDefaultsOnly, Category = "RPG|UI")
    TSubclassOf<URPGRootUILayout> RootLayoutClass;

    UPROPERTY(EditDefaultsOnly, Category = "RPG|UI")
    int32 RootLayoutZOrder = 0;

    UPROPERTY(EditDefaultsOnly, Category = "RPG|UI")
    bool bAutoInitializeRootLayout = true;

    UPROPERTY(EditDefaultsOnly, Category = "RPG|UI|HUD")
    TSubclassOf<UUserWidget> GameplayHUDClass;

    UPROPERTY(EditDefaultsOnly, Category = "RPG|UI|HUD")
    bool bAutoInitializeGameplayHUD = true;

    UPROPERTY(EditDefaultsOnly, Category = "Input")
    TObjectPtr<UInputAction> NavigateAction = nullptr;

    UPROPERTY(EditDefaultsOnly, Category = "Input")
    TObjectPtr<UInputAction> SwitchUIPageAction = nullptr;

    UPROPERTY(EditDefaultsOnly, Category = "Input")
    TObjectPtr<UInputAction> ConfirmAction = nullptr;

    UPROPERTY(EditDefaultsOnly, Category = "Input")
    TObjectPtr<UInputAction> CancelAction = nullptr;

private:
    UPROPERTY(Transient)
    TObjectPtr<UUserWidget> GameplayHUD;

    UPROPERTY(Transient)
    TObjectPtr<URPGRootUILayout> RootLayout;

    UPROPERTY(Transient)
    FGameplayTagContainer UIControlTags;

private:
    APlayerController* GetOwningPlayerController() const;
    UUIWidgetStack* GetStackForLayer(ERPGUILayer Layer) const;

    UWidgetBase* PushWidgetInternal(ERPGUILayer Layer, TSubclassOf<UWidgetBase> WidgetClass, const FRPGUIOpenArgs& Args,
        bool bClosePreviousWidget, FGameplayTag MenuAuthorityTag, FGuid RequestId = {});
    bool IsExclusiveMenuOnStack() const;
    void RefreshInputState();

    bool HasAnyActiveBlockingWidget() const;
    bool HasOwnedUIControl() const;
    bool RequestUIControlInternal(UObject* Source, bool bPreservePressedKeys);
    void RestoreControlMode();

private:
    /**
     * Real-time timestamp for the next permitted repeated navigation input.
     * Uses FPlatformTime::Seconds(), so it keeps advancing while the game is paused.
     */
    double NextNavigationAllowedRealTime = 0.0;

    TSet<TWeakObjectPtr<UObject>> UIControlSources;
    FGuid ExclusiveMenuRequestId;
    FGameplayTag ExclusiveMenuAuthorityTag;
    ERPGControlMode PreviousControlMode = ERPGControlMode::Gameplay;
    uint64 RequestedControlModeRevision = 0;
    bool bEndingUIControl = false;
    bool bApplyingUIControl = false;
private:
    friend class FUIWidgetMouseInputProcessor;
    friend class UInteractiveWidget;
    friend class UWidgetBase;

    bool BlockMouseEnterWhileHidden(const FPointerEvent& Event);
    void RouteMouseWheelWhileHidden(float WheelDelta);
    bool IsWidgetMouseActive() const;
    void RefreshMousePage();
    void HideWidgetMouseIfPageStillStacked(const UWidgetBase* Page);
    void HideWidgetMouse();
    void ClearWidgetMouseHover();
    void UpdateMousePresentation(bool bPageChanged = false);

private:
    TSharedPtr<class IInputProcessor> WidgetMouseInputProcessor;
    TWeakObjectPtr<UWidgetBase> MousePage;
    TOptional<FVector2D> MousePositionAtKeyboardInput;
    bool bPendingMouseLeave = false;
    bool bMouseInputUIActive = false;
    bool bPrefersWidgetMouse = false;

private:
    friend class FTaggedUIInputProcessor;
    bool HasTaggedInputControl() const;
    void EndTaggedInputCapture();
    void CancelTaggedInputPresses();
    void UpdateTaggedInputCaptureFocus(bool bFocused);

private:
    FGuid TaggedCaptureHandle;
    TWeakObjectPtr<UObject> TaggedCaptureOwner;
    TWeakObjectPtr<UWidgetBase> TaggedCapturePage;
    UPROPERTY(Transient)
    FTaggedInputCaptureSettings TaggedCaptureSettings;
    FOnCapturedInputEvent TaggedCaptureCallback;
    TMap<FKey, FTaggedInputEvent> TaggedActivePresses;
    bool bTaggedCaptureFocused = true;
    bool bCancellingTaggedPresses = false;
    bool bReleasingTaggedCapture = false;
    TMap<FKey, FGameplayTag> TaggedCaptureKeys;
    TSet<FKey> TaggedDownKeys;
    TSet<FKey> TaggedReleaseFence;
    TSharedPtr<class IInputProcessor> TaggedInputProcessor;

};
