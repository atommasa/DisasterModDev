// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "DataTypes/RPGId.h"
#include "Widgets/Contents/InteractiveWidget.h"
#include "Widgets/MenuBase.h"
#include "RPGInventorySlotPicker.generated.h"

class UButton;
class UImage;
class UItemAsset;
class UItemListEntry;
class UItemListModel;
class UPanelWidget;
class UTextBlock;

UCLASS(Abstract, Blueprintable)
class RPGGAMEPLAY_API URPGInventorySlotChoiceWidget : public UInteractiveWidget
{
	GENERATED_BODY()

public:
	void PresentSlot(int32 Index, bool bUnlocked, const UItemListEntry* Occupant, bool bFocused, bool bUpdated);

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

protected:
	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UButton> SlotButton;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> SlotLabel;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> SlotItemName;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UImage> SlotIcon;

private:
	UFUNCTION()
	void HandleClicked();
};

/** Selects a slot for the item definition supplied in the page's open arguments. */
UCLASS(Abstract, Blueprintable)
class RPGGAMEPLAY_API URPGInventorySlotPickerWidget : public UMenuBase
{
	GENERATED_BODY()

public:
	URPGInventorySlotPickerWidget(const FObjectInitializer& ObjectInitializer);
	virtual bool Confirm_Implementation() override;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual bool IsWidgetNavigatable(const UWidget* Widget) const override;
	virtual void OnNavigationFocusChanged(UWidget* Current, UWidget* Previous) override;

	UFUNCTION(BlueprintCallable, Category="Inventory|Slots")
	void InitializeSlotPresentation();

	/** Returns one item ID per available slot. Empty IDs represent unoccupied slots. */
	UFUNCTION(BlueprintImplementableEvent, Category="Inventory|Slots")
	TArray<FRPGId> ReadSlotItems();

	UFUNCTION(BlueprintImplementableEvent, Category="Inventory|Slots")
	bool TryAssignSlot(const UItemAsset* Definition, int32 SlotIndex);

protected:
	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UPanelWidget> SlotRow;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> TargetItemName;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> SlotStatus;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UButton> BackButton;

	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UTextBlock> BackLabel;

private:
	const UItemAsset* GetAssignmentItem() const;
	void SetSlotItems(TArray<FRPGId> InSlotItems, bool bMarkUpdates = false);
	void RefreshSlotChoices();
	void RefreshSlotStatus();
	FText GetFocusedSlotHint() const;
	int32 GetFocusedSlotIndex() const;
	bool AssignFocusedSlot();

	UFUNCTION()
	void HandleSlotClicked(UInteractiveWidget* Widget);

private:
	UPROPERTY(Transient)
	TObjectPtr<UItemListModel> SlotModel;

	UPROPERTY(Transient)
	TArray<TObjectPtr<URPGInventorySlotChoiceWidget>> SlotChoices;

	TArray<FRPGId> SlotItems;
	TSet<int32> UpdatedSlots;
	FText SlotFeedback;
	bool bAssigning = false;
};
