// Copyright Ironic Studio. All Rights Reserved.

#include "UI/RPGCharacterMenu.h"
#include "Controllers/PlayerActionPolicy.h"

#include "Abilities/AbilityAsset.h"
#include "Assets/RPGAssetLibrary.h"
#include "CharacterSubsystem.h"
#include "Components/Image.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Engine/Texture2D.h"

#define LOCTEXT_NAMESPACE "CharacterSkills"

namespace
{
	const UAbilityAsset* FindSkillDefinition(FRPGId Id)
	{
		const UAbilityAsset* Asset = Id.IsValid() ? URPGAssetLibrary::GetRPGAsset<UAbilityAsset>(Id) : nullptr;
		return Asset && Asset->GetId() == Id ? Asset : nullptr;
	}

	FText GetSkillName(FRPGId Id)
	{
		const UAbilityAsset* Asset = FindSkillDefinition(Id);
		return Asset && !Asset->GetDisplayName().IsEmpty() ? Asset->GetDisplayName() : FText::FromName(Id.Id);
	}

	FText GetSkillLevel(const FCharacterAbilityChoice& Choice)
	{
		return FText::Format(Choice.bInnate ? LOCTEXT("InnateLevel", "Lv {0} · Innate") : LOCTEXT("Level", "Lv {0}"), Choice.Level);
	}

	FText GetSkillResultText(EAbilitySlotResult Result)
	{
		switch (Result)
		{
		case EAbilitySlotResult::Success: return FText::GetEmpty();
		case EAbilitySlotResult::InvalidSlot: return LOCTEXT("InvalidSlot", "This shortcut is unavailable.");
		case EAbilitySlotResult::CharacterUnavailable: return LOCTEXT("CharacterUnavailable", "This character is currently unavailable.");
		case EAbilitySlotResult::MissingCharacterData: return LOCTEXT("MissingCharacterData", "Skill data is unavailable for this character.");
		case EAbilitySlotResult::AbilityNotLearned: return LOCTEXT("AbilityNotLearned", "This character has not learned this skill.");
		case EAbilitySlotResult::MissingAbilityAsset: return LOCTEXT("MissingAbilityAsset", "Skill data is unavailable.");
		case EAbilitySlotResult::NotEquippable: return LOCTEXT("NotEquippable", "Cannot be assigned to a shortcut.");
		case EAbilitySlotResult::CharacterNotAllowed: return LOCTEXT("CharacterNotAllowed", "Cannot be assigned by this character.");
		case EAbilitySlotResult::NotAuthority: return LOCTEXT("NotAuthority", "Only the host can edit skill shortcuts.");
		case EAbilitySlotResult::StateChanged: return LOCTEXT("StateChanged", "Character data changed. Try again when it is ready.");
		}
		return FText::GetEmpty();
	}

	void UpdateRowIcon(URPGCharacterSkillRow& Row)
	{
		const UAbilityAsset* Asset = FindSkillDefinition(Row.GetAbilityId());
		Row.SetIcon(Asset ? Asset->GetIcon().Get() : nullptr);
	}
}

void URPGCharacterSkillRow::Present(FGameplayTag SlotTag, FRPGId Id, const FText& Title, const FText& Detail)
{
	SkillSlot = SlotTag;
	AbilityId = Id;
	RowTitle->SetText(Title);
	RowDetail->SetText(Detail);
	RowDetail->SetVisibility(Detail.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	UpdateRowIcon(*this);
}

void URPGCharacterSkillRow::SetIcon(UTexture2D* Icon)
{
	RowIcon->SetBrushFromTexture(Icon);
	RowIcon->SetVisibility(Icon ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
}

void URPGCharacterDetailWidget::UpdateSkillTab(bool bActive)
{
	if (bActive && bPresenting && SkillsPage && SkillSlots && SkillChoices && SkillListHeading && SkillStatus && SkillDescription && SkillRowClass)
	{
		bSkillTabActive = true;
		RefreshSkills();
	}
	else if (bSkillTabActive)
	{
		bSkillTabActive = false;
		bSkillLoading = false;
		++SkillReadRevision;
		SkillIconLoad.Reset();
		EditingSkillSlot = {};
		FocusedSkillChoice.Reset();
		SkillFeedback = FText::GetEmpty();
		RebuildNavigation();
	}
}

void URPGCharacterDetailWidget::StopSkillPresentation()
{
	// A confirmed edit belongs to the subsystem. Retire its presentation callback when this page closes.
	++SkillReadRevision;
	++SkillChangeRevision;
	bSkillTabActive = false;
	bSkillLoading = false;
	bSkillChangePending = false;
	SkillLoadout = {};
	SkillIconLoad.Reset();
	FocusedSkillSlot = {};
	EditingSkillSlot = {};
	FocusedSkillChoice.Reset();
	SkillFeedback = FText::GetEmpty();
	if (SkillSlots) { SkillSlots->ClearChildren(); }
	if (SkillChoices) { SkillChoices->ClearChildren(); }
}

void URPGCharacterDetailWidget::CloseSkillPicker()
{
	EditingSkillSlot = {};
	FocusedSkillChoice.Reset();
	SkillFeedback = FText::GetEmpty();
	RebuildSkillRows();
}

void URPGCharacterDetailWidget::RefreshSkills()
{
	if (!bSkillTabActive) { return; }
	if (!bSkillChangePending && Characters.IsValid())
	{
		bSkillLoading = true;
		SkillIconLoad.Reset();
		ReadSkills(this, Characters, GetCharacterId(), ++SkillReadRevision);
	}
	RefreshSkillStatus();
}

TRPGCoroutine<void> URPGCharacterDetailWidget::ReadSkills(TWeakObjectPtr<URPGCharacterDetailWidget> Widget,
	TWeakObjectPtr<UCharacterSubsystem> Source, FRPGId CharacterId, uint64 Revision)
{
	if (!Source.IsValid()) { co_return; }
	FCharacterAbilityLoadout Result = co_await Source->ReadCharacterAbilityLoadoutAsync(CharacterId);
	URPGCharacterDetailWidget* Page = Widget.Get();
	if (!Page || !Page->bSkillTabActive || Page->SkillReadRevision != Revision || Page->GetCharacterId() != CharacterId) { co_return; }

	Page->SkillLoadout = MoveTemp(Result);
	Page->bSkillLoading = false;
	if (!Page->SkillLoadout.bCanEdit)
	{
		Page->EditingSkillSlot = {};
		Page->FocusedSkillChoice.Reset();
		Page->SkillFeedback = FText::GetEmpty();
	}
	Page->RebuildSkillRows();
	Page->LoadSkillIcons(CharacterId, Revision);
}

void URPGCharacterDetailWidget::LoadSkillIcons(FRPGId CharacterId, uint64 Revision)
{
	TArray<FSoftObjectPath> Paths;
	for (const FCharacterAbilityChoice& Choice : SkillLoadout.Abilities)
	{
		const UAbilityAsset* Asset = FindSkillDefinition(Choice.AbilityId);
		if (Asset && Asset->GetIcon().IsPending()) { Paths.AddUnique(Asset->GetIcon().ToSoftObjectPath()); }
	}
	if (Paths.IsEmpty()) { return; }

	SkillIconLoad = UAssetManager::GetStreamableManager().RequestAsyncLoad(MoveTemp(Paths),
		FStreamableDelegate::CreateWeakLambda(this, [this, CharacterId, Revision]
		{
			if (!bSkillTabActive || SkillReadRevision != Revision || GetCharacterId() != CharacterId) { return; }
			for (UVerticalBox* Panel : {SkillSlots.Get(), SkillChoices.Get()})
			{
				for (UWidget* Child : Panel->GetAllChildren())
				{
					if (auto* Row = Cast<URPGCharacterSkillRow>(Child)) { UpdateRowIcon(*Row); }
				}
			}
		}));
}

URPGCharacterSkillRow* URPGCharacterDetailWidget::AddSkillRow(UVerticalBox& Panel, FGameplayTag SlotTag, FRPGId Id,
	const FText& Title, const FText& Detail)
{
	URPGCharacterSkillRow* Row = CreateWidget<URPGCharacterSkillRow>(this, SkillRowClass);
	if (!Row) { return nullptr; }
	Row->Present(SlotTag, Id, Title, Detail);
	Row->OnWidgetClicked.AddUniqueDynamic(this, &URPGCharacterDetailWidget::SelectSkillRow);
	Panel.AddChildToVerticalBox(Row)->SetPadding(FMargin(0.f, 0.f, 0.f, 7.f));
	return Row;
}

void URPGCharacterDetailWidget::RebuildSkillRows()
{
	if (!bSkillTabActive) { return; }
	SkillSlots->ClearChildren();
	SkillChoices->ClearChildren();
	SkillDescription->SetText(FText::GetEmpty());
	FText Heading = LOCTEXT("LearnedSkills", "Learned skills");
	FRPGId CurrentAssignment;
	for (int32 Index = 0; Index < SkillLoadout.Slots.Num(); ++Index)
	{
		const FCharacterAbilitySlot& Entry = SkillLoadout.Slots[Index];
		const FText Value = Entry.AbilityId.IsValid() ? GetSkillName(Entry.AbilityId) : LOCTEXT("EmptySlot", "Empty");
		const FText Title = FText::Format(LOCTEXT("SlotTitle", "Slot {0} · {1}"), Index + 1, Value);
		const auto* Ability = SkillLoadout.Abilities.FindByPredicate([&Entry](const auto& Choice) { return Choice.AbilityId == Entry.AbilityId; });
		AddSkillRow(*SkillSlots, Entry.Slot, Entry.AbilityId, Title, Ability ? GetSkillLevel(*Ability) : FText::GetEmpty());
		if (Entry.Slot == EditingSkillSlot)
		{
			CurrentAssignment = Entry.AbilityId;
			Heading = FText::Format(LOCTEXT("ChooseForSlot", "Choose a skill for Slot {0}"), Index + 1);
		}
	}
	SkillListHeading->SetText(Heading);
	if (CurrentAssignment.IsValid())
	{
		AddSkillRow(*SkillChoices, {}, {}, LOCTEXT("UnequipSkill", "Unequip skill"), GetSkillName(CurrentAssignment));
	}
	for (const FCharacterAbilityChoice& Ability : SkillLoadout.Abilities)
	{
		const FText State = Ability.Eligibility == EAbilitySlotResult::Success && Ability.AbilityId == CurrentAssignment
			? LOCTEXT("AssignedHere", "Assigned here") : GetSkillResultText(Ability.Eligibility);
		const FText Level = GetSkillLevel(Ability);
		const FText Detail = State.IsEmpty() ? Level : FText::Format(LOCTEXT("SkillDetail", "{0} · {1}"), Level, State);
		if (auto* Row = AddSkillRow(*SkillChoices, {}, Ability.AbilityId, GetSkillName(Ability.AbilityId), Detail))
		{
			if (EditingSkillSlot.IsValid()) { Row->SetIsEnabled(Ability.Eligibility == EAbilitySlotResult::Success); }
			else { Row->SetVisibility(ESlateVisibility::HitTestInvisible); }
		}
	}
	RefreshSkillStatus();
	RestoreSkillFocus();
}

void URPGCharacterDetailWidget::RefreshSkillStatus()
{
	FText Status;
	const auto Access = UPlayerActionLibrary::GetPlayerActionAvailability(GetOwningPlayer(), RPGPlayerActions::EditSkills);
	if (bSkillChangePending) { Status = LOCTEXT("ApplyingSkill", "Updating shortcut…"); }
	else if (bSkillLoading) { Status = LOCTEXT("ReadingSkills", "Reading skills…"); }
	else if (SkillLoadout.Result != EAbilitySlotResult::Success) { Status = GetSkillResultText(SkillLoadout.Result); }
	else if (!Access.bAllowed) { Status = Access.Reason; }
	else if (!SkillLoadout.bCanEdit) { Status = LOCTEXT("ReadOnly", "Skill shortcuts are currently read-only for this character."); }
	else if (!SkillFeedback.IsEmpty()) { Status = SkillFeedback; }
	else if (EditingSkillSlot.IsValid())
	{
		const auto Choices = SkillChoices->GetAllChildren();
		const bool bHasChoice = Choices.ContainsByPredicate([](const UWidget* Choice) { return Choice->GetIsEnabled(); });
		Status = bHasChoice ? LOCTEXT("ChoiceControls", "F  Confirm     C  Back to slots")
			: LOCTEXT("NoChoices", "No skills can be assigned to this shortcut.     C  Back to slots");
	}
	else if (SkillLoadout.Abilities.IsEmpty()) { Status = LOCTEXT("NoLearnedSkills", "This character has no learned skills."); }
	else { Status = LOCTEXT("SlotControls", "F  Choose a skill     C  Back"); }
	SkillStatus->SetText(Status);
}

void URPGCharacterDetailWidget::RestoreSkillFocus()
{
	const FGameplayTag PreviousSlot = FocusedSkillSlot;
	const TOptional<FRPGId> Choice = FocusedSkillChoice;
	RebuildNavigation();
	if (!IsTop()) { return; }

	const bool bChoosing = EditingSkillSlot.IsValid();
	URPGCharacterSkillRow* First = nullptr;
	for (UWidget* Child : (bChoosing ? SkillChoices : SkillSlots)->GetAllChildren())
	{
		auto* Row = CastChecked<URPGCharacterSkillRow>(Child);
		if (!IsWidgetNavigatable(Row)) { continue; }
		if (!First) { First = Row; }
		const bool bMatches = bChoosing ? Choice.IsSet() && Choice.GetValue() == Row->GetAbilityId() : PreviousSlot == Row->GetSkillSlot();
		if (bMatches)
		{
			SetNavigationFocusByWidget(Row);
			return;
		}
	}
	if (First) { SetNavigationFocusByWidget(First); }
}

void URPGCharacterDetailWidget::UpdateSkillFocus(UWidget* Current, UWidget* Previous)
{
	if (auto* Row = Cast<URPGCharacterSkillRow>(Previous)) { Row->SetFocused(false); }
	if (!bSkillTabActive) { return; }
	auto* Row = Cast<URPGCharacterSkillRow>(Current);
	if (Row)
	{
		Row->SetFocused(true);
		SkillsPage->ScrollWidgetIntoView(Row, false);
		if (EditingSkillSlot.IsValid()) { FocusedSkillChoice = Row->GetAbilityId(); }
		else { FocusedSkillSlot = Row->GetSkillSlot(); }
	}
	const UAbilityAsset* DefinitionForRow = Row ? FindSkillDefinition(Row->GetAbilityId()) : nullptr;
	SkillDescription->SetText(DefinitionForRow ? DefinitionForRow->GetDescription() : FText::GetEmpty());
}

void URPGCharacterDetailWidget::SelectSkillRow(UInteractiveWidget* Widget)
{
	auto* Row = Cast<URPGCharacterSkillRow>(Widget);
	UCharacterSubsystem* Source = Characters.Get();
	if (!Row || !Source || !IsTop() || !IsWidgetNavigatable(Row) || bSkillLoading || bSkillChangePending || !SkillLoadout.bCanEdit) { return; }
	if (!UPlayerActionLibrary::GetPlayerActionAvailability(GetOwningPlayer(), RPGPlayerActions::EditSkills).bAllowed) { RefreshSkillStatus(); return; }

	SetNavigationFocusByWidget(Row);
	SkillFeedback = FText::GetEmpty();
	if (Row->GetSkillSlot().IsValid())
	{
		EditingSkillSlot = Row->GetSkillSlot();
		FocusedSkillChoice = Row->GetAbilityId();
		RebuildSkillRows();
		return;
	}

	bSkillChangePending = true;
	RefreshSkillStatus();
	const FRPGId AbilityId = Row->GetAbilityId();
	if (AbilityId.IsValid()) { AssignSkill(this, Source, GetCharacterId(), EditingSkillSlot, AbilityId, ++SkillChangeRevision); }
	else { FinishSkillChange(Source->UnequipCharacterAbility(GetCharacterId(), EditingSkillSlot), true); }
}

TRPGCoroutine<void> URPGCharacterDetailWidget::AssignSkill(TWeakObjectPtr<URPGCharacterDetailWidget> Widget,
	TWeakObjectPtr<UCharacterSubsystem> Source, FRPGId CharacterId, FGameplayTag SlotTag, FRPGId AbilityId, uint64 Revision)
{
	if (!Source.IsValid()) { co_return; }
	const EAbilitySlotResult Result = co_await Source->EquipCharacterAbilityAsync(CharacterId, SlotTag, AbilityId, [Widget, SlotTag, Revision]()
	{
		const URPGCharacterDetailWidget* Page = Widget.Get();
		return Page && Page->bPresenting && Page->SkillChangeRevision == Revision && Page->EditingSkillSlot == SlotTag &&
			UPlayerActionLibrary::GetPlayerActionAvailability(Page->GetOwningPlayer(), RPGPlayerActions::EditSkills).bAllowed;
	});
	URPGCharacterDetailWidget* Page = Widget.Get();
	if (Page && Page->bPresenting && Page->SkillChangeRevision == Revision && Page->GetCharacterId() == CharacterId)
	{
		Page->FinishSkillChange(Result, false);
	}
}

void URPGCharacterDetailWidget::FinishSkillChange(EAbilitySlotResult Result, bool bRemoving)
{
	bSkillChangePending = false;
	if (!bSkillTabActive) { return; }
	if (Result == EAbilitySlotResult::Success)
	{
		EditingSkillSlot = {};
		FocusedSkillChoice.Reset();
		SkillFeedback = bRemoving ? LOCTEXT("SkillUnequipped", "Skill unequipped.") : LOCTEXT("SkillAssigned", "Skill shortcut updated.");
	}
	else { SkillFeedback = GetSkillResultText(Result); }
	RefreshSkills();
}

#undef LOCTEXT_NAMESPACE
