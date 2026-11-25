// Copyright Ironic Studio. All Rights Reserved.


#include "Widgets/Contents/InteractiveWidget.h"
#include "Components/UIControlComponent.h"
#include "GameFramework/PlayerController.h"
#include "Widgets/NavigationWidget.h"
#include "Kismet/GameplayStatics.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Components/RichTextBlock.h"
#include "Animation/WidgetAnimation.h"

void UInteractiveWidget::NativePreConstruct()
{
    Super::NativePreConstruct();

    if (ContentText)
    {
        ContentText->SetText(DefaultButtonText);
    }

    if (ContentRichText)
    {
        ContentRichText->SetText(DefaultButtonText);
    }
}

void UInteractiveWidget::NativeConstruct()
{
	Super::NativeConstruct();

}

void UInteractiveWidget::SetContext(const FInstancedStruct& InContext)
{
    Context = InContext;
}

FInstancedStruct UInteractiveWidget::GetContext() const
{
    return Context;
}

bool UInteractiveWidget::HasContext() const
{
    return Context.IsValid();
}

void UInteractiveWidget::ClearContext()
{
    Context.Reset();
}

void UInteractiveWidget::NativeOnMouseEnter(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
    const APlayerController* Player = GetOwningPlayer();
    UUIControlComponent* Control = Player ? Player->FindComponentByClass<UUIControlComponent>() : nullptr;
    if (Control && Control->BlockMouseEnterWhileHidden(InMouseEvent))
    {
        return;
    }

    Super::NativeOnMouseEnter(InGeometry, InMouseEvent);
    if (UNavigationWidget* Owner = NavigationOwner.Get())
    {
        const FName Id = Owner->FindNavigationIdForWidget(this);
        if (!Id.IsNone())
        {
            Owner->SetNavigationFocusInternal(Id, false);
            return;
        }
    }
    PlayHover();
}

void UInteractiveWidget::NativeOnMouseLeave(const FPointerEvent& InMouseEvent)
{
    Super::NativeOnMouseLeave(InMouseEvent);
    const UNavigationWidget* Owner = NavigationOwner.Get();
    if (!Owner || Owner->FindNavigationIdForWidget(this).IsNone())
    {
        PlayUnhover();
    }
}

FReply UInteractiveWidget::NativeOnMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
    if (InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
    {
        PlayClick();
        return FReply::Handled();
    }
    
    return FReply::Unhandled();
}

FReply UInteractiveWidget::NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
    if (InMouseEvent.GetEffectingButton() == EKeys::LeftMouseButton)
    {
        return FReply::Handled();
    }

    return FReply::Unhandled();
}

void UInteractiveWidget::PlayHover()
{
    if (HoverAnimation)
    {
        PlayAnimationForward(HoverAnimation);
    }

    if (HoverSound)
    {
        UGameplayStatics::PlaySound2D(this, HoverSound);
    }

    OnHovered();
    OnWidgetHovered.Broadcast(this);
}

void UInteractiveWidget::PlayUnhover()
{
    if (HoverAnimation)
    {
        PlayAnimationReverse(HoverAnimation);
    }

    OnUnhovered();
    OnWidgetUnhovered.Broadcast(this);
}

void UInteractiveWidget::PlayClick()
{
    if (ClickAnimation)
    {
        PlayAnimation(HoverAnimation, 0.0f);
    }

    if (ClickSound)
    {
        UGameplayStatics::PlaySound2D(this, ClickSound);
    }

    OnClicked();
    OnWidgetClicked.Broadcast(this);
}

void UInteractiveWidget::ResetAnimation()
{
    StopAllAnimations();

    // Reset animation playback position to 0 
    if (HoverAnimation)
    {
        SetAnimationCurrentTime(HoverAnimation, 0.0f);
        PlayAnimation(HoverAnimation, HoverAnimation->GetEndTime(), 1, EUMGSequencePlayMode::Reverse, 1.0f);
        StopAnimation(HoverAnimation);
    }

    if (ClickAnimation)
    {
        SetAnimationCurrentTime(ClickAnimation, 0.0f);
        PlayAnimation(ClickAnimation, ClickAnimation->GetEndTime(), 1, EUMGSequencePlayMode::Reverse, 1.0f);
        StopAnimation(ClickAnimation);
    }

    UE_LOG(LogTemp, Warning, TEXT("%s reset animation successfully"), *GetName());
}
