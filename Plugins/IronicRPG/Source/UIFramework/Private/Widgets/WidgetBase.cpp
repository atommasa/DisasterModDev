// Copyright Ironic Studio. All Rights Reserved.

#include "Widgets/WidgetBase.h"

#include "Components/UIControlComponent.h"
#include "Engine/GameViewportClient.h"
#include "Engine/LocalPlayer.h"
#include "Framework/Application/SlateApplication.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "RPGRootUILayout.h"
#include "Widgets/MenuBase.h"
#include "Widgets/SViewport.h"
#include "Widgets/UIWidgetStack.h"

bool UWidgetBase::MoveViewportMouse(TOptional<FVector2D> Position)
{
    APlayerController* Controller = GetOwningPlayer();
    const ULocalPlayer* Player = Controller ? Controller->GetLocalPlayer() : nullptr;
    const UGameViewportClient* Client = Player ? Player->ViewportClient : nullptr;
    const TSharedPtr<SViewport> Viewport = Client ? Client->GetGameViewportWidget() : nullptr;
    if (!FSlateApplication::IsInitialized() || !Viewport || Viewport->GetTickSpaceGeometry().GetLocalSize().IsNearlyZero())
    {
        return false;
    }

    int32 Width = 0;
    int32 Height = 0;
    Controller->GetViewportSize(Width, Height);
    if (Width <= 0 || Height <= 0)
    {
        return false;
    }

    const FVector2D Target = Position.Get(FVector2D(Width / 2, Height / 2));
    if (Target.ContainsNaN())
    {
        return false;
    }

    const int32 X = FMath::RoundToInt(FMath::Clamp(Target.X, 0.0, static_cast<double>(Width - 1)));
    const int32 Y = FMath::RoundToInt(FMath::Clamp(Target.Y, 0.0, static_cast<double>(Height - 1)));
    Controller->SetMouseLocation(X, Y);
    return true;
}

void UWidgetBase::NativeConstruct()
{
    Super::NativeConstruct();

    if (APlayerController* PlayerController = GetOwningPlayer())
    {
        UIControlComponent = PlayerController->FindComponentByClass<UUIControlComponent>();
    }
}

void UWidgetBase::InitializeWidget(const FRPGUIOpenArgs& InArgs)
{
    OpenArgs = InArgs;
    OnWidgetInitialized(InArgs);
}

bool UWidgetBase::SetMousePositionInViewport(FVector2D Position)
{
    return MoveViewportMouse(Position);
}

bool UWidgetBase::CenterMouseInViewport()
{
    return MoveViewportMouse({});
}

void UWidgetBase::HideUIMouseCursor()
{
    if (IsTop())
    {
        UIControlComponent->HideWidgetMouse();
    }
}

bool UWidgetBase::Confirm_Implementation()
{
    return false;
}

void UWidgetBase::Cancel_Implementation()
{
    if (bCanCancel)
    {
        RequestClose();
    }
}

void UWidgetBase::RequestClose()
{
    if (UIControlComponent && IsTop())
    {
        UIControlComponent->CloseTopInteractiveWidget();
    }
}

bool UWidgetBase::IsTop() const
{
    if (!UIControlComponent)
    {
        return false;
    }

    UWidgetBase* TopUI = UIControlComponent->GetTopInteractiveWidget();
    if (TopUI == this)
    {
        return true;
    }

    if (const UMenuBase* TopMenu = Cast<UMenuBase>(TopUI))
    {
        return TopMenu->GetCurrentWidget() == this;
    }

    return false;
}

void UWidgetBase::RefreshStackMousePolicy()
{
    // The stack can call this before Slate constructs the widget.
    if (const APlayerController* PlayerController = GetOwningPlayer())
    {
        UUIControlComponent* Control = PlayerController->FindComponentByClass<UUIControlComponent>();
        const URPGRootUILayout* Root = Control ? Control->GetRootLayout() : nullptr;
        const UPanelWidget* Stack = GetParent();
        if (Root && Stack && (Stack == Root->GetMenuStack() || Stack == Root->GetModalStack() || Stack == Root->GetSystemStack()))
        {
            Control->RefreshMousePage();
        }
    }
}

void UWidgetBase::NotifyPushedToStack()
{
    RefreshStackMousePolicy();
    OnPushedToStack();
}

void UWidgetBase::NotifyHiddenByStack()
{
    OnHiddenByStack();
}

void UWidgetBase::NotifyRestoredByStack()
{
    OnRestoredByStack();
}

void UWidgetBase::NotifyPoppedFromStack()
{
    RefreshStackMousePolicy();
    OnPoppedFromStack();
}

void UWidgetBase::PlayUISoundEffect(USoundBase* Sound)
{
    if (Sound)
    {
        UGameplayStatics::PlaySound2D(this, Sound);
    }
}
