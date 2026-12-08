// Copyright Ironic Studio. All Rights Reserved.

#include "Widgets/UIWidgetStack.h"

#include "Widgets/WidgetBase.h"

#include "Components/OverlaySlot.h"

bool UUIWidgetStack::PushWidget(UWidgetBase* Widget, bool bClosePreviousWidget)
{
    return PushWidgetInternal(Widget, bClosePreviousWidget, FGameplayTag());
}

bool UUIWidgetStack::PushWidgetInternal(UWidgetBase* Widget, bool bClosePreviousWidget, FGameplayTag MenuAuthorityTag)
{
    FGameplayTag ExistingAuthorityTag;
    if (!IsValid(Widget) || ContainsWidget(Widget) || (MenuAuthorityTag.IsValid() && GetMenuAuthorityWidget(ExistingAuthorityTag)))
    {
        return false;
    }

    if (Widget->GetParent())
    {
        UE_LOG(
            LogTemp,
            Warning,
            TEXT("UIWidgetStack::PushWidget failed: %s already has a parent."),
            *Widget->GetName()
        );

        return false;
    }

    UOverlaySlot* NewSlot = AddChildToOverlay(Widget);

    if (!NewSlot)
    {
        UE_LOG(
            LogTemp,
            Error,
            TEXT("UIWidgetStack::PushWidget failed: cannot create Overlay Slot.")
        );

        return false;
    }

    // Building the Slate child can run Blueprint Construct and push another page.
    if (Widget->GetParent() != this)
    {
        return false;
    }

    if (MenuAuthorityTag.IsValid() && GetMenuAuthorityWidget(ExistingAuthorityTag))
    {
        Widget->RemoveFromParent();
        return false;
    }

    NewSlot->SetHorizontalAlignment(HAlign_Fill);
    NewSlot->SetVerticalAlignment(VAlign_Fill);

    UWidgetBase* HiddenPreviousWidget = bClosePreviousWidget ? GetTopWidget() : nullptr;
    WidgetStack.Add({Widget, HiddenPreviousWidget, MenuAuthorityTag});
    Widget->SetVisibility(ESlateVisibility::Visible);
    if (ContainsWidget(Widget) && ContainsWidget(HiddenPreviousWidget))
    {
        HiddenPreviousWidget->SetVisibility(ESlateVisibility::Hidden);
        if (ContainsWidget(Widget) && ContainsWidget(HiddenPreviousWidget))
        {
            HiddenPreviousWidget->NotifyHiddenByStack();
        }
    }

    if (!ContainsWidget(Widget))
    {
        return false;
    }

    Widget->NotifyPushedToStack();

    return true;
}

UWidgetBase* UUIWidgetStack::PopWidget()
{
    UWidgetBase* PoppedWidget = GetTopWidget();
    if (!PoppedWidget)
    {
        return nullptr;
    }

    RemoveWidget(PoppedWidget);

    return PoppedWidget;
}

bool UUIWidgetStack::RemoveWidget(UWidgetBase* Widget)
{
    if (!Widget)
    {
        return false;
    }

    const int32 WidgetIndex = WidgetStack.IndexOfByPredicate([Widget](const FUIWidgetStackEntry& Entry) { return Entry.Widget == Widget; });
    if (WidgetIndex == INDEX_NONE)
    {
        return false;
    }

    UWidgetBase* HiddenPreviousWidget = WidgetStack[WidgetIndex].HiddenPreviousWidget;
    WidgetStack.RemoveAt(WidgetIndex);

    Widget->NotifyPoppedFromStack();
    Widget->RemoveFromParent();

    RestoreHiddenPreviousWidget(HiddenPreviousWidget);

    return true;
}

bool UUIWidgetStack::PopToWidget(UWidgetBase* Widget)
{
    if (!ContainsWidget(Widget))
    {
        return false;
    }

    while (GetTopWidget() != Widget)
    {
        PopWidget();
        if (!ContainsWidget(Widget))
        {
            return false;
        }
    }

    return true;
}

void UUIWidgetStack::ClearWidgets()
{
    while (!IsEmpty())
    {
        PopWidget();
    }
}

UWidgetBase* UUIWidgetStack::GetTopWidget() const
{
    return WidgetStack.IsEmpty() ? nullptr : WidgetStack.Last().Widget.Get();
}

bool UUIWidgetStack::ContainsWidget(const UWidgetBase* Widget) const
{
    return Widget && WidgetStack.ContainsByPredicate([Widget](const FUIWidgetStackEntry& Entry) { return Entry.Widget == Widget; });
}

UWidgetBase* UUIWidgetStack::GetMenuAuthorityWidget(FGameplayTag& OutTag) const
{
    const FUIWidgetStackEntry* Authority = WidgetStack.FindByPredicate(
        [](const FUIWidgetStackEntry& Entry) { return Entry.MenuAuthorityTag.IsValid(); });
    OutTag = Authority ? Authority->MenuAuthorityTag : FGameplayTag();
    return Authority ? Authority->Widget.Get() : nullptr;
}

void UUIWidgetStack::RestoreHiddenPreviousWidget(UWidgetBase* HiddenPreviousWidget)
{
    const auto IsStillCovered = [HiddenPreviousWidget](const FUIWidgetStackEntry& Entry)
    {
        return Entry.HiddenPreviousWidget == HiddenPreviousWidget;
    };
    if (ContainsWidget(HiddenPreviousWidget) && !WidgetStack.ContainsByPredicate(IsStillCovered))
    {
        HiddenPreviousWidget->SetVisibility(ESlateVisibility::Visible);
        HiddenPreviousWidget->NotifyRestoredByStack();
    }
}
