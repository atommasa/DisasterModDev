// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Widgets/NavigationWidget.h"
#include "MenuBase.generated.h"

/**
 * A menu can navigate its own regions or forward input to the active page of a widget switcher.
 */
UCLASS()
class UIFRAMEWORK_API UMenuBase : public UNavigationWidget
{
	GENERATED_BODY()
	
protected:
	virtual void NativeConstruct() override;
	virtual bool IsWidgetNavigatable(const UWidget* Widget) const override;

public: // Widget Actions
	// Switch widget
	UFUNCTION(BlueprintCallable)
	bool SwitchWidget(UWidgetBase* Widget);

	// Switch widget by index
	UFUNCTION(BlueprintCallable)
	bool SwitchWidgetByIndex(int32 Index);

	// Switch widget by direction
	UFUNCTION(BlueprintCallable)
	bool SwitchWidgetByDirection(EUINavigation Direction);

	UFUNCTION(BlueprintImplementableEvent)
	void OnSwitchWidget(int32 CurrentIndex, int32 LastIndex);

public: // UDisasterWidgetBase
	virtual bool HandlesPageSwitchInput() const override { return bAllowSwitchingInput; }
	virtual void HandlePageSwitchInput(EUINavigation Direction) override { SwitchWidgetByDirection(Direction); }

	// Confirm current selection button
	virtual bool Confirm_Implementation() override;

	// Navigate to the next button in the specified direction
	virtual bool Navigate(EUINavigation Direction) override;
	virtual void AddButton(FIntPoint Coord, UInteractiveWidget* Button) override;
	virtual void RemoveButton(FIntPoint Coord) override;

public:
	UFUNCTION(BlueprintCallable)
	UWidgetBase* GetCurrentWidget() const { return CurrentWidget; }

protected:
	UPROPERTY(BlueprintReadOnly, meta=(BindWidgetOptional))
	class UWidgetSwitcher* WidgetSwitcher;

	UPROPERTY()
	UWidgetBase* CurrentWidget = nullptr;

	// If true, allows switching input
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Menu")
	bool bAllowSwitchingInput = true;

	// If true, switching pages will wrap around when reaching the ends
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Menu")
	bool bWrapSwitching = true;

protected: // Sound Effect
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Sound")
	USoundBase* SwitchWidgetSound;

};
