// Copyright Ironic Studio. All Rights Reserved.

#include "UI/RPGInGameSaveMenu.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/ScrollBox.h"
#include "Components/ScrollBoxSlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "RPGGameMode.h"
#include "SaveGame/RPGSaveGameMetadata.h"

#define LOCTEXT_NAMESPACE "RPGInGameSaveMenu"

namespace
{
	const FLinearColor ButtonColor(0.68f, 0.72f, 0.79f);
	const FLinearColor FocusedColor(1.f, 0.82f, 0.52f);

	FText GetSlotLabel(int32 SlotIndex)
	{
		return SlotIndex == 0 ? LOCTEXT("Autosave", "Autosave") : FText::Format(LOCTEXT("Slot", "Slot {0}"), SlotIndex);
	}
}

void URPGInGameSaveSlotButton::InitializeSlot(URPGInGameSaveMenu& InMenu, int32 InSlotIndex)
{
	Menu = &InMenu;
	SlotIndex = InSlotIndex;
	OnClicked.AddUniqueDynamic(this, &URPGInGameSaveSlotButton::SelectSlot);
}

void URPGInGameSaveSlotButton::SelectSlot()
{
	if (URPGInGameSaveMenu* Page = Menu.Get()) { Page->ChooseSlot(SlotIndex); }
}

URPGInGameSaveMenu::URPGInGameSaveMenu(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
	bShowMouseCursor = true;
	StaticNavigationRegions.Add({TEXT("SaveActions"), FWidgetChild(nullptr, TEXT("SaveActions")), ERPGNavigationRegionLayout::VerticalList});
}

TSharedRef<SWidget> URPGInGameSaveMenu::RebuildWidget()
{
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		auto* Overlay = WidgetTree->ConstructWidget<UOverlay>();
		WidgetTree->RootWidget = Overlay;
		auto* Frame = WidgetTree->ConstructWidget<USizeBox>();
		Frame->SetWidthOverride(480.f);
		Frame->SetMaxDesiredHeight(525.f);
		UOverlaySlot* FrameSlot = Overlay->AddChildToOverlay(Frame);
		FrameSlot->SetHorizontalAlignment(HAlign_Center);
		FrameSlot->SetVerticalAlignment(VAlign_Center);
		auto* Background = WidgetTree->ConstructWidget<UBorder>();
		Background->SetBrushColor(FLinearColor(0.035f, 0.045f, 0.064f, 0.98f));
		Background->SetPadding(FMargin(24.f));
		Frame->SetContent(Background);
		auto* Body = WidgetTree->ConstructWidget<UVerticalBox>();
		Background->SetContent(Body);
		Title = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("SavePageTitle"));
		FSlateFontInfo TitleFont = Title->GetFont();
		TitleFont.Size = 24;
		Title->SetFont(TitleFont);
		Body->AddChildToVerticalBox(Title)->SetPadding(FMargin(0.f, 0.f, 0.f, 14.f));
		Actions = WidgetTree->ConstructWidget<UScrollBox>(UScrollBox::StaticClass(), TEXT("SaveActions"));
		Body->AddChildToVerticalBox(Actions);
		Feedback = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("SaveFeedback"));
		Feedback->SetAutoWrapText(true);
		Body->AddChildToVerticalBox(Feedback)->SetPadding(FMargin(0.f, 12.f, 0.f, 0.f));
	}
	return Super::RebuildWidget();
}

void URPGInGameSaveMenu::NativeConstruct()
{
	Super::NativeConstruct();
	if (ARPGGameMode* Mode = ARPGGameMode::GetRPGGameMode(this))
	{
		Mode->OnPlayerActionAvailabilityChanged.AddUniqueDynamic(this, &URPGInGameSaveMenu::RefreshPage);
	}
	RefreshPage();
}

void URPGInGameSaveMenu::NativeDestruct()
{
	if (ARPGGameMode* Mode = ARPGGameMode::GetRPGGameMode(this)) { Mode->OnPlayerActionAvailabilityChanged.RemoveAll(this); }
	Super::NativeDestruct();
}

void URPGInGameSaveMenu::AddButtonLabel(UButton& Button, const FText& Label, const FPlayerActionAvailability& Access)
{
	auto* Text = WidgetTree->ConstructWidget<UTextBlock>();
	Text->SetText(Access.bAllowed ? Label : FText::Format(LOCTEXT("DisabledAction", "{0}\n{1}"), Label, Access.Reason));
	Text->SetAutoWrapText(true);
	Button.SetContent(Text);
	Button.SetBackgroundColor(ButtonColor);
	Button.SetIsEnabled(Access.bAllowed);
	Button.SetToolTipText(Access.Reason);
	Actions->AddChild(&Button);
	if (auto* RowLayout = Cast<UScrollBoxSlot>(Button.Slot)) { RowLayout->SetPadding(FMargin(0.f, 0.f, 0.f, 6.f)); }
}

void URPGInGameSaveMenu::RefreshPage()
{
	if (!Actions) { return; }
	Actions->ClearChildren();
	APlayerController* Player = GetOwningPlayer();
	FText Message = OperationFeedback;
	if (!ActiveAction.IsSet())
	{
		Title->SetText(LOCTEXT("Title", "Save & Load"));
		auto* Save = WidgetTree->ConstructWidget<UButton>();
		Save->OnClicked.AddDynamic(this, &URPGInGameSaveMenu::ChooseSave);
		AddButtonLabel(*Save, LOCTEXT("Save", "Save Game"), UPlayerActionLibrary::GetPlayerActionAvailability(Player, RPGPlayerActions::SaveGame));
		auto* Load = WidgetTree->ConstructWidget<UButton>();
		Load->OnClicked.AddDynamic(this, &URPGInGameSaveMenu::ChooseLoad);
		AddButtonLabel(*Load, LOCTEXT("Load", "Load Game"), UPlayerActionLibrary::GetPlayerActionAvailability(Player, RPGPlayerActions::LoadGame));
	}
	else
	{
		const FGameplayTag Action = *ActiveAction;
		const bool bSaving = Action == RPGPlayerActions::SaveGame;
		const auto Access = UPlayerActionLibrary::GetPlayerActionAvailability(Player, Action);
		Title->SetText(bSaving ? LOCTEXT("Save", "Save Game") : LOCTEXT("Load", "Load Game"));
		if (!Access.bAllowed) { Message = Access.Reason; }
		if (PendingSlot.IsSet())
		{
			auto* Confirm = WidgetTree->ConstructWidget<UButton>();
			Confirm->OnClicked.AddDynamic(this, &URPGInGameSaveMenu::ConfirmSlot);
			const FText Prompt = bSaving ? LOCTEXT("ConfirmSave", "Save to {0}") : LOCTEXT("ConfirmLoad", "Load {0}");
			AddButtonLabel(*Confirm, FText::Format(Prompt, GetSlotLabel(*PendingSlot)), Access);
			if (Access.bAllowed && !bSaving) { Message = LOCTEXT("DiscardProgress", "Loading replaces any progress since your last save."); }
		}
		else if (auto* Saves = UGameInstance::GetSubsystem<USaveGameSubsystem>(GetGameInstance()))
		{
			const int32 ManualSlots = Saves->GetSaveSlotsMetaData().Num();
			for (int32 Index = bSaving ? 1 : 0; Index <= ManualSlots; ++Index)
			{
				const FString SlotName = Saves->GetValidSlotName(Index);
				const bool bExists = Saves->DoesSaveExist(SlotName);
				if (!bSaving && !bExists) { continue; }
				const FInstancedStruct SlotMetadata = Saves->GetSaveMetaData(SlotName);
				const auto* Metadata = SlotMetadata.GetPtr<FRPGSaveGameMetadata>();
				const FText Details = !bExists ? LOCTEXT("Empty", "Empty") : Metadata && Metadata->SaveTime != FDateTime::MinValue()
					? FText::AsDateTime(Metadata->SaveTime) : LOCTEXT("ExistingSave", "Saved game");
				auto* Row = WidgetTree->ConstructWidget<URPGInGameSaveSlotButton>();
				Row->InitializeSlot(*this, Index);
				AddButtonLabel(*Row, FText::Format(LOCTEXT("SlotDetails", "{0} · {1}"), GetSlotLabel(Index), Details), Access);
			}
			if (!bSaving && !Actions->HasAnyChildren() && Message.IsEmpty()) { Message = LOCTEXT("NoSaves", "There are no saved games."); }
		}
	}

	auto* Back = WidgetTree->ConstructWidget<UButton>();
	Back->OnClicked.AddDynamic(static_cast<UWidgetBase*>(this), &UWidgetBase::Cancel);
	AddButtonLabel(*Back, LOCTEXT("Back", "Back"));
	Feedback->SetText(Message);
	RebuildNavigation();
	ResetNavigationFocus();
}

void URPGInGameSaveMenu::ChooseSave()
{
	ChooseAction(RPGPlayerActions::SaveGame);
}

void URPGInGameSaveMenu::ChooseLoad()
{
	ChooseAction(RPGPlayerActions::LoadGame);
}

void URPGInGameSaveMenu::ChooseAction(FGameplayTag Action)
{
	if (!IsTop()) { return; }
	const auto Access = UPlayerActionLibrary::GetPlayerActionAvailability(GetOwningPlayer(), Action);
	if (Access.bAllowed) { ActiveAction = Action; }
	OperationFeedback = Access.Reason;
	RefreshPage();
}

void URPGInGameSaveMenu::ChooseSlot(int32 SlotIndex)
{
	if (!IsTop() || !ActiveAction.IsSet()) { return; }
	const auto Access = UPlayerActionLibrary::GetPlayerActionAvailability(GetOwningPlayer(), *ActiveAction);
	OperationFeedback = Access.Reason;
	if (Access.bAllowed)
	{
		PendingSlot = SlotIndex;
		if (const auto* Saves = UGameInstance::GetSubsystem<USaveGameSubsystem>(GetGameInstance());
			*ActiveAction == RPGPlayerActions::SaveGame && Saves && Saves->DoesSaveExist(Saves->GetValidSlotName(SlotIndex)))
		{
			OperationFeedback = LOCTEXT("Overwrite", "This will overwrite the selected save.");
		}
	}
	RefreshPage();
}

void URPGInGameSaveMenu::ConfirmSlot()
{
	if (!IsTop() || !ActiveAction.IsSet() || !PendingSlot.IsSet()) { return; }
	ARPGGameMode* Mode = ARPGGameMode::GetRPGGameMode(this);
	if (!Mode) { return; }
	const FGameplayTag Action = *ActiveAction;
	const auto Result = Mode->RequestPlayerSlotAction(GetOwningPlayer(), Action, *PendingSlot);
	if (Result.bAllowed && Action == RPGPlayerActions::LoadGame) { return; }
	if (Result.bAllowed) { PendingSlot.Reset(); }
	OperationFeedback = Result.bAllowed ? LOCTEXT("Saved", "Game saved.") : Result.Reason;
	RefreshPage();
}

void URPGInGameSaveMenu::Cancel_Implementation()
{
	if (!IsTop()) { return; }
	if (PendingSlot.IsSet()) { PendingSlot.Reset(); }
	else if (ActiveAction.IsSet()) { ActiveAction.Reset(); }
	else { Super::Cancel_Implementation(); return; }
	OperationFeedback = FText::GetEmpty();
	RefreshPage();
}

void URPGInGameSaveMenu::OnNavigationFocusChanged(UWidget* Current, UWidget* Previous)
{
	Super::OnNavigationFocusChanged(Current, Previous);
	if (auto* Button = Cast<UButton>(Previous)) { Button->SetBackgroundColor(ButtonColor); }
	if (auto* Button = Cast<UButton>(Current))
	{
		Button->SetBackgroundColor(FocusedColor);
		Actions->ScrollWidgetIntoView(Button, false);
	}
}

#undef LOCTEXT_NAMESPACE
