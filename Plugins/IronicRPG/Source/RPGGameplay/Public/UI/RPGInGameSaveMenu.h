// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "Components/Button.h"
#include "Controllers/PlayerActionPolicy.h"
#include "Widgets/MenuBase.h"
#include "RPGInGameSaveMenu.generated.h"

class UPanelWidget;
class UScrollBox;
class UTextBlock;
class URPGInGameSaveMenu;

UCLASS()
class URPGInGameSaveSlotButton : public UButton
{
	GENERATED_BODY()

public:
	void InitializeSlot(URPGInGameSaveMenu& InMenu, int32 InSlotIndex);

private:
	UFUNCTION()
	void SelectSlot();

private:
	TWeakObjectPtr<URPGInGameSaveMenu> Menu;
	int32 SlotIndex = INDEX_NONE;
};

/** In-game save and load operations. The title screen has its own continue and new-game routes. */
UCLASS()
class RPGGAMEPLAY_API URPGInGameSaveMenu : public UMenuBase
{
	GENERATED_BODY()

public:
	URPGInGameSaveMenu(const FObjectInitializer& ObjectInitializer);
	virtual void Cancel_Implementation() override;

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void OnNavigationFocusChanged(UWidget* Current, UWidget* Previous) override;

private:
	friend class URPGInGameSaveSlotButton;

	UFUNCTION()
	void RefreshPage();
	UFUNCTION()
	void ChooseSave();
	UFUNCTION()
	void ChooseLoad();
	UFUNCTION()
	void ConfirmSlot();
	void ChooseAction(FGameplayTag Action);
	void ChooseSlot(int32 SlotIndex);
	void AddButtonLabel(UButton& Button, const FText& Label, const FPlayerActionAvailability& Access = {});

private:
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> Title;
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> Feedback;
	UPROPERTY(Transient)
	TObjectPtr<UScrollBox> Actions;

	TOptional<FGameplayTag> ActiveAction;
	TOptional<int32> PendingSlot;
	FText OperationFeedback;
};
