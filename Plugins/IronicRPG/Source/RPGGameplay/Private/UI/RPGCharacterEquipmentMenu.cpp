// Copyright Ironic Studio. All Rights Reserved.

#include "UI/RPGCharacterMenu.h"
#include "Controllers/PlayerActionPolicy.h"

#include "Assets/RPGAssetLibrary.h"
#include "CharacterSubsystem.h"
#include "Characters/CharacterAsset.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Engine/Texture2D.h"
#include "Items/ItemAsset.h"
#include "Kismet/BlueprintAsyncActionBase.h"
#include "Settings/EquipmentSettings.h"
#include "UI/ItemListModel.h"

#define LOCTEXT_NAMESPACE "RPGCharacterEquipment"

namespace
{
	FText EquipmentSlotName(FGameplayTag Slot)
	{
		const FText* Name = GetDefault<UEquipmentSettings>()->SlotTypes.Find(Slot);
		return Name ? *Name : FText::FromName(Slot.GetTagName());
	}
}

void URPGCharacterDetailWidget::RefreshEquipment()
{
	if (!bPresenting || !bEquipmentTabActive) { return; }
	OnEquipmentRefreshRequested();
	if (EditingSlot.IsValid())
	{
		if (CanChangeEquipment()) { OnEquipmentChoicesRequested(); }
		else { CloseEquipmentPicker(); }
	}
}

void URPGCharacterDetailWidget::SetEquipment(const FEquipmentSaveData& Equipment)
{
	if (!bPresenting || (bHasEquipment && DisplayedEquipment == Equipment)) { return; }
	bHasEquipment = true;
	DisplayedEquipment = Equipment;
	RefreshEquipmentItems();
}

void URPGCharacterDetailWidget::SetEquipmentChoices(const TMap<FRPGId, FEquipmentInventoryEntry>& Snapshot, bool bReady)
{
	if (!bPresenting || !EditingSlot.IsValid()) { return; }
	bHasEquipmentChoices = true;
	bEquipmentInventoryReady = bReady;
	EquipmentInventory = Snapshot;
	RefreshEquipmentItems();
	LoadEquipmentOwners();
}

void URPGCharacterDetailWidget::RefreshEquipmentItems()
{
	if (!bPresenting) { return; }
	if (!EquipmentItems)
	{
		EquipmentItems = NewObject<UItemListModel>(this);
		EquipmentItems->OnEntriesUpdated.AddUObject(this, &URPGCharacterDetailWidget::RebuildEquipmentRows);
	}

	TSet<FRPGId> ItemIds;
	for (const auto& Occupied : DisplayedEquipment.Slots) { ItemIds.Add(Occupied.Value); }
	for (const auto& Item : EquipmentInventory) { ItemIds.Add(Item.Key); }

	TArray<FItemListRecord> Records;
	Records.Reserve(ItemIds.Num());
	for (FRPGId Id : ItemIds) { Records.AddDefaulted_GetRef().ItemId = Id; }
	Records.Sort([](const FItemListRecord& A, const FItemListRecord& B) { return A.ItemId.Id.LexicalLess(B.ItemId.Id); });
	EquipmentItems->SetRecords(MoveTemp(Records));
}

void URPGCharacterDetailWidget::LoadEquipmentOwners()
{
	TArray<FRPGId> Owners;
	for (const auto& Item : EquipmentInventory)
	{
		for (const FEquipmentAssignment& Assignment : Item.Value.Assignments)
		{
			if (Assignment.CharacterId.IsValid() && !RequestedEquipmentOwners.Contains(Assignment.CharacterId))
			{
				Owners.Add(Assignment.CharacterId);
				RequestedEquipmentOwners.Add(Assignment.CharacterId);
			}
		}
	}
	if (Owners.IsEmpty()) { return; }

	const uint64 Revision = DefinitionRevision;
	URPGAssetLibrary::LoadAssetArrayByRPGIdsAsync(Owners, {}, [WeakThis = TWeakObjectPtr<URPGCharacterDetailWidget>(this), Revision](
		TArray<URPGPrimaryAsset*> Assets)
	{
		URPGCharacterDetailWidget* Page = WeakThis.Get();
		if (!Page || !Page->bPresenting || Page->DefinitionRevision != Revision) { return; }
		TArray<FSoftObjectPath> Portraits;
		for (URPGPrimaryAsset* Asset : Assets)
		{
			if (UCharacterAsset* Owner = Cast<UCharacterAsset>(Asset))
			{
				Page->EquipmentOwners.Add(Owner->GetId(), Owner);
				if (!Owner->GetPortrait().IsNull()) { Portraits.AddUnique(Owner->GetPortrait().ToSoftObjectPath()); }
			}
		}
		if (Page->EditingSlot.IsValid()) { Page->RebuildEquipmentRows(); }
		if (!Portraits.IsEmpty())
		{
			const auto RefreshPortraits = FStreamableDelegate::CreateWeakLambda(Page, [Page, Revision]
			{
				if (Page->bPresenting && Page->DefinitionRevision == Revision && Page->EditingSlot.IsValid())
				{
					Page->RebuildEquipmentRows();
				}
			});
			Page->EquipmentPortraitLoads.Add(UAssetManager::GetStreamableManager().RequestAsyncLoad(Portraits, RefreshPortraits));
		}
	});
}

bool URPGCharacterDetailWidget::CanChangeEquipment() const
{
	const UCharacterSubsystem* Source = Characters.Get();
	const FRPGId Id = GetCharacterId();
	if (!bPresenting || !bHasEquipment || DisplayedEquipment.bPendingInitialGrant || !Source || !Source->CharacterDataMap.Contains(Id))
	{
		return false;
	}
	const auto State = Source->GetCharacterRosterState(Id);
	return State.bUnlocked && !State.bTemporarilyAway &&
		UPlayerActionLibrary::GetPlayerActionAvailability(GetOwningPlayer(), RPGPlayerActions::EditEquipment).bAllowed;
}

void URPGCharacterDetailWidget::RebuildEquipmentRows()
{
	const bool bChoosing = EditingSlot.IsValid();
	EquipmentRows->ClearChildren();
	EquipmentChoices->ClearChildren();
	EquipmentRows->SetVisibility(bChoosing ? ESlateVisibility::Collapsed : ESlateVisibility::SelfHitTestInvisible);
	EquipmentChoices->SetVisibility(bChoosing ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Collapsed);
	EquipmentPickerTitle->SetVisibility(bChoosing ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);

	FText Status = EquipmentFeedback;
	if (bChoosing)
	{
		EquipmentPickerTitle->SetText(FText::Format(LOCTEXT("ChooseEquipment", "Choose equipment · {0}"), EquipmentSlotName(EditingSlot)));
		EquipmentStatus->SetText(Status);
		RebuildEquipmentChoices();
	}
	else
	{
		if (bDefinitionLoading || !bHasEquipment) { Status = LOCTEXT("EquipmentLoading", "Loading equipped items…"); }
		else if (!Definition || !EquipmentRowClass) { Status = LOCTEXT("EquipmentUnavailable", "Equipment data is unavailable."); }
		else if (Definition->GetEquipmentSlots().IsEmpty()) { Status = LOCTEXT("NoEquipmentSlots", "This character has no equipment slots."); }
		else
		{
			for (const FEquipmentSlotDefinition& SlotDefinition : Definition->GetEquipmentSlots())
			{
				const FGameplayTag SlotTag = SlotDefinition.Slot;
				const FRPGId ItemId = DisplayedEquipment.Slots.FindRef(SlotTag);
				const UItemAsset* Item = EquipmentItems ? EquipmentItems->FindDefinition(ItemId) : nullptr;
				FText ItemName = LOCTEXT("EmptySlot", "Not equipped");
				if (ItemId.IsValid())
				{
					ItemName = Item && !Item->GetDisplayName().IsEmpty() ? Item->GetDisplayName() : FText::FromName(ItemId.Id);
				}
				AddEquipmentRow(*EquipmentRows, SlotTag, ItemId, EquipmentSlotName(SlotTag), ItemName, Item ? Item->Icon.Get() : nullptr, true);
			}
			if (Status.IsEmpty())
			{
				const auto Access = UPlayerActionLibrary::GetPlayerActionAvailability(GetOwningPlayer(), RPGPlayerActions::EditEquipment);
				if (!Access.bAllowed) { Status = Access.Reason; }
				else
				{
					Status = CanChangeEquipment() ? LOCTEXT("EquipmentSlotInput", "F  Choose equipment")
						: LOCTEXT("ReadOnlyEquipment", "This character's equipment is currently read-only.");
				}
			}
		}
		EquipmentStatus->SetText(Status);
	}
	RestoreEquipmentFocus();
}

void URPGCharacterDetailWidget::RebuildEquipmentChoices()
{
	if (!bHasEquipmentChoices)
	{
		EquipmentStatus->SetText(LOCTEXT("ChoicesLoading", "Loading available equipment…"));
		return;
	}

	const bool bCanChoose = CanChangeEquipment() && !bEquipmentChangePending;
	const FRPGId Equipped = DisplayedEquipment.Slots.FindRef(EditingSlot);
	if (Equipped.IsValid())
	{
		const UItemAsset* Item = EquipmentItems->FindDefinition(Equipped);
		AddEquipmentRow(*EquipmentChoices, {}, {}, LOCTEXT("Unequip", "Unequip"),
			Item ? Item->GetDisplayName() : FText::FromName(Equipped.Id), Item ? Item->Icon.Get() : nullptr, bCanChoose);
	}

	int32 MatchingItems = 0;
	bool bHasAvailableCopy = false;
	const FEquipmentSlotDefinition* SlotDefinition = Definition ? Definition->FindEquipmentSlot(EditingSlot) : nullptr;
	for (const UItemListEntry* Entry : EquipmentItems->GetEntries())
	{
		const FEquipmentInventoryEntry* Item = EquipmentInventory.Find(Entry->ItemId);
		const UItemAsset* DefinitionItem = EquipmentItems->FindDefinition(Entry->ItemId);
		if (!SlotDefinition || !Item || !DefinitionItem || DefinitionItem->IsInstanced() || !DefinitionItem->MatchesEquipmentSlot(*SlotDefinition))
		{
			continue;
		}
		++MatchingItems;

		if (Item->AvailableQuantity > 0)
		{
			bHasAvailableCopy = true;
			const FText Status = LOCTEXT("AvailableCopy", "Available");
			for (int32 CopyIndex = 0; CopyIndex < Item->AvailableQuantity; ++CopyIndex)
			{
				AddEquipmentRow(*EquipmentChoices, {}, Entry->ItemId, Entry->DisplayName, Status, Entry->Icon.Get(),
					bCanChoose && bEquipmentInventoryReady, CopyIndex);
			}
		}
		for (const FEquipmentAssignment& Assignment : Item->Assignments)
		{
			const UCharacterAsset* Owner = EquipmentOwners.FindRef(Assignment.CharacterId);
			const FText OwnerName = Owner && !Owner->GetDisplayName().IsEmpty() ? Owner->GetDisplayName() : FText::FromName(Assignment.CharacterId.Id);
			const FText EquippedBy = FText::Format(LOCTEXT("EquippedBy", "Equipped by {0}"), OwnerName);
			if (URPGCharacterEquipmentRow* Row = AddEquipmentRow(*EquipmentChoices, {}, Entry->ItemId, Entry->DisplayName, EquippedBy, Entry->Icon.Get(), false))
			{
				Row->ShowOwner(OwnerName, Owner ? Owner->GetPortrait().Get() : nullptr);
			}
		}
	}

	if (bEquipmentChangePending) { EquipmentStatus->SetText(LOCTEXT("ChangingEquipment", "Updating equipment…")); }
	else if (!EquipmentFeedback.IsEmpty()) { EquipmentStatus->SetText(EquipmentFeedback); }
	else if (!bEquipmentInventoryReady) { EquipmentStatus->SetText(LOCTEXT("EquipmentNotReady", "Equipment is not ready.  C  Back to slots")); }
	else if (EquipmentItems->HasPendingDefinitions()) { EquipmentStatus->SetText(LOCTEXT("ChoicesLoading", "Loading available equipment…")); }
	else if (MatchingItems == 0 && !Equipped.IsValid())
	{
		EquipmentStatus->SetText(LOCTEXT("NoMatchingItems", "No compatible equipment.  C  Back to slots"));
	}
	else if (!bHasAvailableCopy && !Equipped.IsValid())
	{
		EquipmentStatus->SetText(LOCTEXT("AllAssigned", "All compatible equipment is equipped.  C  Back to slots"));
	}
	else { EquipmentStatus->SetText(LOCTEXT("EquipmentChoiceInput", "F  Confirm     C  Back to slots")); }
}

URPGCharacterEquipmentRow* URPGCharacterDetailWidget::AddEquipmentRow(UVerticalBox& Panel, FGameplayTag SlotTag, FRPGId ItemId,
	const FText& Title, const FText& Detail, UTexture2D* Icon, bool bSelectable, int32 CopyIndex)
{
	URPGCharacterEquipmentRow* Row = EquipmentRowClass ? CreateWidget<URPGCharacterEquipmentRow>(this, EquipmentRowClass) : nullptr;
	if (!Row) { return nullptr; }
	Row->Present(SlotTag, ItemId, Title, Detail, Icon, bSelectable, CopyIndex);
	Row->OnWidgetClicked.AddUniqueDynamic(this, &URPGCharacterDetailWidget::SelectEquipmentRow);
	Panel.AddChildToVerticalBox(Row)->SetPadding(FMargin(0.f, 0.f, 0.f, 7.f));
	return Row;
}

bool URPGCharacterDetailWidget::IsWidgetNavigatable(const UWidget* Widget) const
{
	if (const auto* Row = Cast<URPGCharacterSkillRow>(Widget))
	{
		const UVerticalBox* Panel = EditingSkillSlot.IsValid() ? SkillChoices.Get() : SkillSlots.Get();
		return bSkillTabActive && Row->GetParent() == Panel && Row->GetIsEnabled() && Super::IsWidgetNavigatable(Row);
	}
	if (const auto* Row = Cast<URPGCharacterEquipmentRow>(Widget))
	{
		const UVerticalBox* Panel = EditingSlot.IsValid() ? EquipmentChoices.Get() : EquipmentRows.Get();
		return bEquipmentTabActive && Row->GetParent() == Panel && Row->GetIsEnabled() && Super::IsWidgetNavigatable(Row);
	}
	return !EditingSlot.IsValid() && !EditingSkillSlot.IsValid() && Super::IsWidgetNavigatable(Widget);
}

void URPGCharacterDetailWidget::RestoreEquipmentFocus()
{
	RebuildNavigation();
	if (!bEquipmentTabActive) { return; }

	const bool bChoosing = EditingSlot.IsValid();
	URPGCharacterEquipmentRow* First = nullptr;
	for (UWidget* Child : (bChoosing ? EquipmentChoices : EquipmentRows)->GetAllChildren())
	{
		URPGCharacterEquipmentRow* Row = CastChecked<URPGCharacterEquipmentRow>(Child);
		if (!IsWidgetNavigatable(Row)) { continue; }
		if (!First) { First = Row; }
		const bool bMatch = bChoosing ? FocusedEquipmentChoice.IsSet() && FocusedEquipmentChoice.GetValue() == Row->GetChoiceKey()
			: FocusedEquipmentSlot == Row->GetEquipmentSlot();
		if (bMatch)
		{
			SetNavigationFocusByWidget(Row);
			return;
		}
	}
	if (First) { SetNavigationFocusByWidget(First); }
}

void URPGCharacterDetailWidget::OnNavigationFocusChanged(UWidget* Current, UWidget* Previous)
{
	Super::OnNavigationFocusChanged(Current, Previous);
	UpdateSkillFocus(Current, Previous);
	if (auto* Row = Cast<URPGCharacterEquipmentRow>(Previous)) { Row->SetFocused(false); }
	if (auto* Row = Cast<URPGCharacterEquipmentRow>(Current))
	{
		Row->SetFocused(true);
		EquipmentPage->ScrollWidgetIntoView(Row, false);
		if (EditingSlot.IsValid()) { FocusedEquipmentChoice = Row->GetChoiceKey(); }
		else { FocusedEquipmentSlot = Row->GetEquipmentSlot(); }
	}
}

void URPGCharacterDetailWidget::SelectEquipmentRow(UInteractiveWidget* Widget)
{
	const auto* Row = Cast<URPGCharacterEquipmentRow>(Widget);
	if (!IsTop() || !Row || bEquipmentChangePending || !IsWidgetNavigatable(Row)) { return; }
	if (!CanChangeEquipment())
	{
		RefreshEquipment();
		RebuildEquipmentRows();
		return;
	}

	SetNavigationFocusByWidget(Widget);
	if (!EditingSlot.IsValid())
	{
		EditingSlot = Row->GetEquipmentSlot();
		EquipmentFeedback = FText::GetEmpty();
		FocusedEquipmentChoice.Reset();
		RebuildEquipmentRows();
		OnEquipmentChoicesRequested();
		return;
	}

	const FRPGId Item = Row->GetItemId();
	bRemovingEquipment = !Item.IsValid();
	bEquipmentChangePending = true;
	EquipmentFeedback = FText::GetEmpty();
	RebuildEquipmentRows();
	if (bRemovingEquipment) { OnUnequipRequested(EditingSlot); }
	else { OnEquipRequested(EditingSlot, Item); }
}

void URPGCharacterDetailWidget::TrackEquipRequest(UBlueprintAsyncActionBase* Request)
{
	if (bPresenting && bEquipmentChangePending) { PendingEquipRequest = Request; }
}

void URPGCharacterDetailWidget::FinishEquipmentChange(bool bSuccess, const FString& Diagnostic)
{
	if (!bPresenting || !bEquipmentChangePending) { return; }
	PendingEquipRequest = nullptr;
	bEquipmentChangePending = false;
	if (bSuccess)
	{
		EquipmentFeedback = bRemovingEquipment ? LOCTEXT("UnequipSucceeded", "Equipment removed.") : LOCTEXT("EquipSucceeded", "Equipment updated.");
		CloseEquipmentPicker();
	}
	else
	{
		EquipmentFeedback = Diagnostic.IsEmpty() ? LOCTEXT("EquipmentFailed", "Could not change equipment.") : FText::FromString(Diagnostic);
	}
	RefreshEquipment();
}

void URPGCharacterDetailWidget::CancelEquipmentChange()
{
	bEquipmentChangePending = false;
	if (UBlueprintAsyncActionBase* Request = PendingEquipRequest.Get())
	{
		PendingEquipRequest = nullptr;
		OnCancelEquipRequest(Request);
	}
}

void URPGCharacterDetailWidget::CloseEquipmentPicker()
{
	FocusedEquipmentSlot = EditingSlot;
	EditingSlot = {};
	FocusedEquipmentChoice.Reset();
	bHasEquipmentChoices = false;
	bEquipmentInventoryReady = false;
	EquipmentInventory.Reset();
	CancelEquipmentChange();
	RefreshEquipmentItems();
}

void URPGCharacterDetailWidget::StopEquipmentPresentation()
{
	CancelEquipmentChange();
	EquipmentInventory.Reset();
	EquipmentOwners.Reset();
	RequestedEquipmentOwners.Reset();
	EquipmentPortraitLoads.Reset();
	if (EquipmentItems)
	{
		EquipmentItems->OnEntriesUpdated.RemoveAll(this);
		EquipmentItems->Reset();
		EquipmentItems = nullptr;
	}
	bEquipmentTabActive = false;
	bHasEquipmentChoices = false;
	bEquipmentInventoryReady = false;
	FocusedEquipmentSlot = {};
	EditingSlot = {};
	FocusedEquipmentChoice.Reset();
	EquipmentFeedback = FText::GetEmpty();
}

#undef LOCTEXT_NAMESPACE
