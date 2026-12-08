// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "UIDataTypes.h"
#include "WidgetBase.generated.h"

/**
 * Base class for a complete UI page managed by UUIWidgetStack.
 *
 * Gameplay/page behavior remains in Blueprint.  UUIControlComponent owns
 * input binding and routes actions to the top-most page.
 */
UCLASS(Abstract, Blueprintable)
class UIFRAMEWORK_API UWidgetBase : public UUserWidget
{
    GENERATED_BODY()

protected:
    virtual void NativeConstruct() override;

    /** Gives the foreground page wheel input while pointer interaction is hidden. */
    virtual void HandleMouseWheelWhileHidden(float WheelDelta) {}

public:
    virtual bool HandlesPageSwitchInput() const { return false; }
    virtual void HandlePageSwitchInput(EUINavigation Direction) {}

    UFUNCTION(BlueprintCallable, Category = "RPG|UI", meta=(AutoCreateRefTerm = "InArgs"))
    void InitializeWidget(const FRPGUIOpenArgs& InArgs);

    UFUNCTION(BlueprintPure, Category = "RPG|UI")
    const FRPGUIOpenArgs& GetOpenArgs() const { return OpenArgs; }

    // Confirm current UI selection.
    UFUNCTION(BlueprintCallable, BlueprintNativeEvent, Category = "RPG|UI")
    bool Confirm();
    virtual bool Confirm_Implementation();

    // Cancel current UI.  The default behavior closes this page when it is
    // the top interactive page and bCanCancel is true.
    UFUNCTION(BlueprintCallable, BlueprintNativeEvent, Category = "RPG|UI")
    void Cancel();
    virtual void Cancel_Implementation();

    UFUNCTION(BlueprintCallable, Category = "RPG|UI")
    void RequestClose();

    UFUNCTION(BlueprintPure, Category = "RPG|UI")
    bool IsTop() const;

    UFUNCTION(BlueprintPure, Category = "RPG|UI")
    bool ShouldBlockGameplayInput() const { return bBlockGameplayInput; }

    // Whether this page allows the cursor to appear when the mouse moves.
    UFUNCTION(BlueprintPure, Category = "RPG|UI")
    bool ShouldShowMouseCursor() const { return bShowMouseCursor; }

    /** Moves the cursor to game viewport pixels, measured from its top-left corner. Clamps to the viewport bounds. */
    UFUNCTION(BlueprintCallable, Category = "RPG|UI|Mouse")
    bool SetMousePositionInViewport(FVector2D Position);

    /** Moves the cursor to the center of the game viewport. */
    UFUNCTION(BlueprintCallable, Category = "RPG|UI|Mouse")
    bool CenterMouseInViewport();

    /** Use when a custom keyboard or gamepad action takes over from the mouse on the active page. */
    UFUNCTION(BlueprintCallable, Category = "RPG|UI|Mouse")
    void HideUIMouseCursor();

    // Called only by UUIWidgetStack.  They are public so the stack does not
    // need to know any concrete page subclasses.
    void NotifyPushedToStack();
    void NotifyHiddenByStack();
    void NotifyRestoredByStack();
    void NotifyPoppedFromStack();

protected:
    UFUNCTION(BlueprintImplementableEvent, Category = "RPG|UI")
    void OnWidgetInitialized(const FRPGUIOpenArgs& InArgs);

    UFUNCTION(BlueprintImplementableEvent, Category = "RPG|UI")
    void OnPushedToStack();

    UFUNCTION(BlueprintImplementableEvent, Category = "RPG|UI")
    void OnHiddenByStack();

    UFUNCTION(BlueprintImplementableEvent, Category = "RPG|UI")
    void OnRestoredByStack();

    UFUNCTION(BlueprintImplementableEvent, Category = "RPG|UI")
    void OnPoppedFromStack();

    UPROPERTY(BlueprintReadOnly, Category = "RPG|UI")
    TObjectPtr<class UUIControlComponent> UIControlComponent = nullptr;

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "RPG|UI")
    bool bCanCancel = true;

    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "RPG|UI")
    bool bBlockGameplayInput = true;

    // Allow mouse movement to reveal the cursor and enable pointing, clicking and scrolling on this page.
    UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "RPG|UI|Mouse", meta=(DisplayName="Use Mouse"))
    bool bShowMouseCursor = false;

    UFUNCTION(BlueprintCallable, Category = "RPG|UI")
    void PlayUISoundEffect(USoundBase* Sound);

private:
    friend class UUIControlComponent;

    bool MoveViewportMouse(TOptional<FVector2D> Position);
    void RefreshStackMousePolicy();

private:
    UPROPERTY(Transient)
    FRPGUIOpenArgs OpenArgs;
};
