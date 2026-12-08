// Copyright Ironic Studio. All Rights Reserved.

#include "UI/RPGInventorySlotPicker.h"
#include "Controllers/PlayerActionPolicy.h"

#include "Components/Button.h"
#include "Components/Image.h"
#include "Components/PanelWidget.h"
#include "Components/TextBlock.h"
#include "Engine/Texture2D.h"
#include "Items/ItemAsset.h"
#include "UI/ItemListModel.h"

#define LOCTEXT_NAMESPACE "RPGInventorySlotPicker"

namespace
{
	FText DescribeSlotEdit(const TArray<FRPGId>& Before, const TArray<FRPGId>& After, FRPGId ItemId)
	{
		const int32 PreviousSlot = Before.Find(ItemId);
		const int32 AssignedSlot = After.Find(ItemId);
		if (PreviousSlot == AssignedSlot)
		{
			return LOCTEXT("SlotsRefreshed", "Slots refreshed.");
		}
		if (AssignedSlot == INDEX_NONE)
		{
			return FText::Format(LOCTEXT("RemovedFromSlot", "Removed from slot {0}."), PreviousSlot + 1);
		}

		const FRPGId PreviousOccupant = Before.IsValidIndex(AssignedSlot) ? Before[AssignedSlot] : FRPGId();
		if (PreviousSlot == INDEX_NONE)
		{
			const FText Result = PreviousOccupant.IsValid()
				? LOCTEXT("ReplacedSlot", "Replaced the item in slot {0}.") : LOCTEXT("AssignedToSlot", "Assigned to slot {0}.");
			return FText::Format(Result, AssignedSlot + 1);
		}

		const bool bSwapped = PreviousOccupant.IsValid() && After.IsValidIndex(PreviousSlot) && After[PreviousSlot] == PreviousOccupant;
		const FText Result = bSwapped ? LOCTEXT("SwappedSlots", "Swapped slots {0} and {1}.") : LOCTEXT("MovedSlot", "Moved from slot {0} to slot {1}.");
		return FText::Format(Result, PreviousSlot + 1, AssignedSlot + 1);
	}
}

void URPGInventorySlotChoiceWidget::NativeConstruct()
{
	Super::NativeConstruct();
	SlotButton->OnClicked.AddUniqueDynamic(this, &URPGInventorySlotChoiceWidget::HandleClicked);
}

void URPGInventorySlotChoiceWidget::NativeDestruct()
{
	SlotButton->OnClicked.RemoveDynamic(this, &URPGInventorySlotChoiceWidget::HandleClicked);
	Super::NativeDestruct();
}

void URPGInventorySlotChoiceWidget::PresentSlot(int32 Index, bool bUnlocked, const UItemListEntry* Occupant, bool bFocused, bool bUpdated)
{
	const FLinearColor FocusColor(0.39f, 0.80f, 0.91f);
	const FLinearColor UpdatedColor(0.98f, 0.79f, 0.46f);
	SlotButton->SetIsEnabled(bUnlocked);
	SlotButton->SetBackgroundColor(bFocused ? FLinearColor(0.11f, 0.36f, 0.45f) : FLinearColor(0.08f, 0.13f, 0.19f));
	const FLinearColor LabelColor = bUpdated ? UpdatedColor : (bFocused ? FocusColor : FLinearColor::White);
	SlotLabel->SetColorAndOpacity(FSlateColor(LabelColor));
	SlotLabel->SetText(FText::Format(LOCTEXT("SlotNumber", "Slot {0}"), Index + 1));
	const FText EmptyText = bUnlocked ? LOCTEXT("EmptySlot", "Empty") : LOCTEXT("LockedSlot", "Locked");
	SlotItemName->SetText(Occupant ? Occupant->DisplayName : EmptyText);
	UTexture2D* Icon = Occupant ? Occupant->Icon.Get() : nullptr;
	SlotIcon->SetBrushFromTexture(Icon);
	SlotIcon->SetVisibility(Icon ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
}

void URPGInventorySlotChoiceWidget::HandleClicked() { PlayClick(); }

URPGInventorySlotPickerWidget::URPGInventorySlotPickerWidget(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
	bShowMouseCursor = true;
	bAllowSwitchingInput = false;
	DefaultFocusNavigationId = TEXT("Slot_1");
	StaticNavigationRegions.Add({TEXT("Slots"), FWidgetChild(nullptr, TEXT("SlotRow")), ERPGNavigationRegionLayout::HorizontalList});
}

void URPGInventorySlotPickerWidget::NativeConstruct()
{
	Super::NativeConstruct();
	SlotModel = NewObject<UItemListModel>(this);
	SlotModel->OnEntriesUpdated.AddUObject(this, &URPGInventorySlotPickerWidget::RefreshSlotChoices);
	for (UWidget* Child : SlotRow->GetAllChildren())
	{
		if (auto* Choice = Cast<URPGInventorySlotChoiceWidget>(Child))
		{
			SlotChoices.Add(Choice);
			Choice->OnWidgetClicked.AddUniqueDynamic(this, &URPGInventorySlotPickerWidget::HandleSlotClicked);
		}
	}
	BackButton->OnClicked.AddUniqueDynamic(this, &URPGInventorySlotPickerWidget::Cancel);
	if (BackLabel)
	{
		BackLabel->SetText(LOCTEXT("ReturnToInventory", "Back to inventory (C)"));
	}
	InitializeSlotPresentation();
}

void URPGInventorySlotPickerWidget::NativeDestruct()
{
	BackButton->OnClicked.RemoveDynamic(this, &URPGInventorySlotPickerWidget::Cancel);
	for (URPGInventorySlotChoiceWidget* Choice : SlotChoices)
	{
		Choice->OnWidgetClicked.RemoveDynamic(this, &URPGInventorySlotPickerWidget::HandleSlotClicked);
	}
	SlotChoices.Reset();
	SlotItems.Reset();
	UpdatedSlots.Reset();
	SlotFeedback = FText::GetEmpty();
	SlotModel->OnEntriesUpdated.RemoveAll(this);
	SlotModel->Reset();
	SlotModel = nullptr;
	Super::NativeDestruct();
}

const UItemAsset* URPGInventorySlotPickerWidget::GetAssignmentItem() const
{
	const UItemAsset* Definition = Cast<UItemAsset>(GetOpenArgs().ContextObject);
	return Definition && !Definition->IsInstanced() && Definition->GetId().IsValid() ? Definition : nullptr;
}

void URPGInventorySlotPickerWidget::InitializeSlotPresentation()
{
	if (!SlotModel)
	{
		return;
	}

	const UItemAsset* Item = GetAssignmentItem();
	FText ItemName;
	if (Item)
	{
		ItemName = Item->GetDisplayName().IsEmpty() ? FText::FromName(Item->GetId().Id) : Item->GetDisplayName();
	}
	TargetItemName->SetText(ItemName);
	TArray<FRPGId> InitialItems = Item ? ReadSlotItems() : TArray<FRPGId>();
	SlotFeedback = Item && InitialItems.IsEmpty() ? LOCTEXT("NoSlots", "No slots are available.") : FText::GetEmpty();
	SetSlotItems(MoveTemp(InitialItems));
}

void URPGInventorySlotPickerWidget::SetSlotItems(TArray<FRPGId> InSlotItems, bool bMarkUpdates)
{
	UpdatedSlots.Reset();
	if (bMarkUpdates)
	{
		for (int32 Index = 0; Index < SlotChoices.Num(); ++Index)
		{
			const bool bWasUnlocked = SlotItems.IsValidIndex(Index);
			const bool bIsUnlocked = InSlotItems.IsValidIndex(Index);
			if (bWasUnlocked != bIsUnlocked || (bIsUnlocked && SlotItems[Index] != InSlotItems[Index]))
			{
				UpdatedSlots.Add(Index);
			}
		}
	}
	const bool bInitialSlots = SlotItems.IsEmpty();
	SlotItems = MoveTemp(InSlotItems);
	const int32 VisibleSlots = FMath::Min(SlotChoices.Num(), SlotItems.Num());
	bool bAvailabilityChanged = false;
	for (int32 Index = 0; Index < SlotChoices.Num(); ++Index)
	{
		const bool bUnlocked = Index < VisibleSlots;
		if (SlotChoices[Index]->GetIsEnabled() != bUnlocked)
		{
			SlotChoices[Index]->SetIsEnabled(bUnlocked);
			bAvailabilityChanged = true;
		}
	}
	if (bAvailabilityChanged)
	{
		RebuildNavigation();
	}

	if (VisibleSlots > 0 && (bInitialSlots || !SlotItems.IsValidIndex(GetFocusedSlotIndex())))
	{
		const UItemAsset* Item = GetAssignmentItem();
		const int32 ExistingSlot = Item ? SlotItems.Find(Item->GetId()) : INDEX_NONE;
		const int32 EmptySlot = SlotItems.IndexOfByPredicate([](const FRPGId& ItemId) { return !ItemId.IsValid(); });
		const int32 PreferredSlot = ExistingSlot != INDEX_NONE && ExistingSlot < VisibleSlots ? ExistingSlot : EmptySlot;
		if (PreferredSlot != INDEX_NONE && PreferredSlot < VisibleSlots)
		{
			SetNavigationFocusByWidget(SlotChoices[PreferredSlot]);
		}
		if (!GetFocusedNavigationTarget())
		{
			ResetNavigationFocus();
		}
	}

	TArray<FItemListRecord> Records;
	TSet<FRPGId> Recorded;
	for (int32 Index = 0; Index < VisibleSlots; ++Index)
	{
		const FRPGId ItemId = SlotItems[Index];
		if (ItemId.IsValid() && !Recorded.Contains(ItemId))
		{
			Recorded.Add(ItemId);
			Records.AddDefaulted_GetRef().ItemId = ItemId;
		}
	}
	SlotModel->SetRecords(MoveTemp(Records));
}

void URPGInventorySlotPickerWidget::RefreshSlotChoices()
{
	const int32 FocusedSlot = GetFocusedSlotIndex();
	TMap<FRPGId, const UItemListEntry*> Occupants;
	for (const UItemListEntry* Entry : SlotModel->GetEntries())
	{
		Occupants.Add(Entry->ItemId, Entry);
	}
	for (int32 Index = 0; Index < SlotChoices.Num(); ++Index)
	{
		const bool bUnlocked = SlotItems.IsValidIndex(Index);
		const UItemListEntry* Occupant = bUnlocked ? Occupants.FindRef(SlotItems[Index]) : nullptr;
		SlotChoices[Index]->PresentSlot(Index, bUnlocked, Occupant, FocusedSlot == Index, UpdatedSlots.Contains(Index));
	}
	RefreshSlotStatus();
}

void URPGInventorySlotPickerWidget::RefreshSlotStatus()
{
	const FText Hint = GetFocusedSlotHint();
	if (SlotFeedback.IsEmpty() || Hint.IsEmpty())
	{
		SlotStatus->SetText(SlotFeedback.IsEmpty() ? Hint : SlotFeedback);
		return;
	}
	SlotStatus->SetText(FText::Format(LOCTEXT("SlotFeedbackWithHint", "{0}\n{1}"), SlotFeedback, Hint));
}

FText URPGInventorySlotPickerWidget::GetFocusedSlotHint() const
{
	const UItemAsset* Item = GetAssignmentItem();
	const int32 FocusedSlot = GetFocusedSlotIndex();
	if (!Item || !SlotItems.IsValidIndex(FocusedSlot))
	{
		return FText::GetEmpty();
	}

	const int32 PreviousSlot = SlotItems.Find(Item->GetId());
	if (PreviousSlot == FocusedSlot)
	{
		return FText::Format(LOCTEXT("RemoveSlotHint", "F · Remove from slot {0}"), FocusedSlot + 1);
	}

	const bool bOccupied = SlotItems[FocusedSlot].IsValid();
	if (PreviousSlot == INDEX_NONE)
	{
		const FText Hint = bOccupied ? LOCTEXT("ReplaceSlotHint", "F · Replace item in slot {0}") : LOCTEXT("AssignSlotHint", "F · Assign to slot {0}");
		return FText::Format(Hint, FocusedSlot + 1);
	}

	const FText Hint = bOccupied ? LOCTEXT("SwapSlotHint", "F · Swap slots {0} and {1}") : LOCTEXT("MoveSlotHint", "F · Move from slot {0} to slot {1}");
	return FText::Format(Hint, PreviousSlot + 1, FocusedSlot + 1);
}

bool URPGInventorySlotPickerWidget::IsWidgetNavigatable(const UWidget* Widget) const
{
	return Super::IsWidgetNavigatable(Widget) && Widget->GetIsEnabled();
}

void URPGInventorySlotPickerWidget::OnNavigationFocusChanged(UWidget* Current, UWidget* Previous)
{
	if (SlotModel)
	{
		RefreshSlotChoices();
	}
}

int32 URPGInventorySlotPickerWidget::GetFocusedSlotIndex() const
{
	return SlotChoices.IndexOfByKey(Cast<URPGInventorySlotChoiceWidget>(GetFocusedNavigationWidget()));
}

void URPGInventorySlotPickerWidget::HandleSlotClicked(UInteractiveWidget* Widget)
{
	if (IsTop() && IsWidgetNavigatable(Widget))
	{
		SetNavigationFocusByWidget(Widget);
		if (GetFocusedNavigationTarget() == Widget)
		{
			AssignFocusedSlot();
		}
	}
}

bool URPGInventorySlotPickerWidget::Confirm_Implementation()
{
	return GetFocusedSlotIndex() != INDEX_NONE ? AssignFocusedSlot() : Super::Confirm_Implementation();
}

bool URPGInventorySlotPickerWidget::AssignFocusedSlot()
{
	const UItemAsset* Item = GetAssignmentItem();
	const int32 FocusedSlot = GetFocusedSlotIndex();
	if (bAssigning || !IsTop() || !SlotItems.IsValidIndex(FocusedSlot) || !Item)
	{
		return false;
	}
	const auto Access = UPlayerActionLibrary::GetPlayerActionAvailability(GetOwningPlayer(), RPGPlayerActions::EditQuickCombatItems);
	if (!Access.bAllowed) { SlotStatus->SetText(Access.Reason); return false; }

	const TGuardValue<bool> AssignGuard(bAssigning, true);
	TArray<FRPGId> CurrentItems = ReadSlotItems();
	if (CurrentItems != SlotItems)
	{
		SlotFeedback = LOCTEXT("SlotsChanged", "Slot contents changed. Choose a slot again.");
		SetSlotItems(MoveTemp(CurrentItems));
		return false;
	}

	const FRPGId ItemId = Item->GetId();
	const bool bApplied = TryAssignSlot(Item, FocusedSlot);
	if (SlotModel)
	{
		TArray<FRPGId> UpdatedItems = ReadSlotItems();
		SlotFeedback = bApplied ? DescribeSlotEdit(CurrentItems, UpdatedItems, ItemId) : LOCTEXT("SlotEditFailed", "Could not update the slot.");
		SetSlotItems(MoveTemp(UpdatedItems), bApplied);
	}
	return bApplied;
}

#undef LOCTEXT_NAMESPACE
