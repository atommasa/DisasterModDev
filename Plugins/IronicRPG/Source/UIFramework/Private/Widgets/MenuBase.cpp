// Copyright Ironic Studio. All Rights Reserved.


#include "Widgets/MenuBase.h"
#include "Components/Button.h"
#include "Components/WidgetSwitcher.h"

void UMenuBase::NativeConstruct()
{
	Super::NativeConstruct();

	// Get the current widget from the switcher
	if (WidgetSwitcher && WidgetSwitcher->GetNumWidgets() > 0)
	{
		CurrentWidget = Cast<UWidgetBase>(WidgetSwitcher->GetActiveWidget());
		if (CurrentWidget && CurrentWidget->Implements<UNavigationInterface>())
		{
			Cast<INavigationInterface>(CurrentWidget)->ResetNavigationFocus();
		}
	}
}

bool UMenuBase::SwitchWidget(UWidgetBase* Widget)
{
	if (!Widget || !WidgetSwitcher)
	{
		return false;
	}
	
	if (WidgetSwitcher->GetNumWidgets() > 0)
	{
		int32 LastIndex = WidgetSwitcher->GetActiveWidgetIndex();

		WidgetSwitcher->SetActiveWidget(Widget);
		CurrentWidget = Widget;
		if (CurrentWidget && CurrentWidget->Implements<UNavigationInterface>())
		{
			Cast<INavigationInterface>(CurrentWidget)->ResetNavigationFocus();
		}

		OnSwitchWidget(WidgetSwitcher->GetActiveWidgetIndex(), LastIndex);
		return true;
	}

	return false;
}

bool UMenuBase::SwitchWidgetByIndex(int32 Index)
{
	if (WidgetSwitcher && WidgetSwitcher->GetNumWidgets() > Index)
	{
		int32 LastIndex = WidgetSwitcher->GetActiveWidgetIndex();

		WidgetSwitcher->SetActiveWidgetIndex(Index);
		CurrentWidget = Cast<UWidgetBase>(WidgetSwitcher->GetActiveWidget());
		if (CurrentWidget && CurrentWidget->Implements<UNavigationInterface>())
		{
			Cast<INavigationInterface>(CurrentWidget)->ResetNavigationFocus();
		}
		
		OnSwitchWidget(Index, LastIndex);
		return true;
	}

	return false;
}

bool UMenuBase::SwitchWidgetByDirection(EUINavigation Direction)
{
	if (!bAllowSwitchingInput)
	{
		return false;
	}

	if (WidgetSwitcher && WidgetSwitcher->GetNumWidgets() > 0)
	{
		const int32 NumWidgets = WidgetSwitcher->GetNumWidgets();
		const int32 CurrentIndex = WidgetSwitcher->GetActiveWidgetIndex();
		int32 NewIndex = CurrentIndex;

		switch (Direction)
		{
		case EUINavigation::Left:
			NewIndex = CurrentIndex - 1;
			if (NewIndex < 0)
			{
				NewIndex = bWrapSwitching ? NumWidgets - 1 : 0;
			}
			break;

		case EUINavigation::Right:
			NewIndex = CurrentIndex + 1;
			if (NewIndex >= NumWidgets)
			{
				NewIndex = bWrapSwitching ? 0 : NumWidgets - 1;
			}
			break;

		default:
			return false;
		}

		return SwitchWidgetByIndex(NewIndex);
	}

	return false;
}

bool UMenuBase::Confirm_Implementation()
{
	return CurrentWidget ? CurrentWidget->Confirm() : Super::Confirm_Implementation();
}

bool UMenuBase::Navigate(EUINavigation Direction)
{
	if (CurrentWidget && CurrentWidget->Implements<UNavigationInterface>())
	{
		return Cast<INavigationInterface>(CurrentWidget)->Navigate(Direction);
	}
	
	return CurrentWidget ? false : Super::Navigate(Direction);
}

bool UMenuBase::IsWidgetNavigatable(const UWidget* Widget) const
{
	if (const UButton* Button = Cast<UButton>(Widget))
	{
		return Button->GetIsEnabled() && UWidget::ConvertSerializedVisibilityToRuntime(Button->GetVisibility()).IsVisible();
	}
	return Super::IsWidgetNavigatable(Widget);
}

void UMenuBase::AddButton(FIntPoint Coord, UInteractiveWidget* Button)
{
	if (UNavigationWidget* Page = Cast<UNavigationWidget>(CurrentWidget))
	{
		Page->AddButton(Coord, Button);
	}
}

void UMenuBase::RemoveButton(FIntPoint Coord)
{
	if (UNavigationWidget* Page = Cast<UNavigationWidget>(CurrentWidget))
	{
		Page->RemoveButton(Coord);
	}
}
