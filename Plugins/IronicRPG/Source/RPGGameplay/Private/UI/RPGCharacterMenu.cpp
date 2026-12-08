// Copyright Ironic Studio. All Rights Reserved.

#include "UI/RPGCharacterMenu.h"
#include "RPGGameMode.h"

#include "Assets/RPGAssetLibrary.h"
#include "CharacterStatSnapshot.h"
#include "CharacterSubsystem.h"
#include "Characters/Attributes/CombatAttributeSet.h"
#include "Characters/Attributes/LevelAttributeSet.h"
#include "Characters/Components/CombatComponent.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/Image.h"
#include "Components/ProgressBar.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "Components/UIControlComponent.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/WidgetSwitcher.h"
#include "Engine/GameInstance.h"

#define LOCTEXT_NAMESPACE "RPGCharacterMenu"

namespace
{
	const FLinearColor PanelColor(0.037f, 0.057f, 0.081f);
	const FLinearColor SelectedColor(0.075f, 0.175f, 0.218f);

	UCharacterSubsystem* FindCharacters(UUserWidget& Widget)
	{
		UGameInstance* Instance = Widget.GetGameInstance();
		return Instance ? Instance->GetSubsystem<UCharacterSubsystem>() : nullptr;
	}

	FText Number(TOptional<float> Value, int32 FractionalDigits = 1)
	{
		if (!Value.IsSet() || !FMath::IsFinite(Value.GetValue())) { return LOCTEXT("MissingValue", "—"); }

		FNumberFormattingOptions Options;
		Options.MaximumFractionalDigits = FractionalDigits;
		return FText::AsNumber(Value.GetValue(), &Options);
	}

	FText Ratio(TOptional<float> Value, TOptional<float> Max)
	{
		return FText::Format(LOCTEXT("CurrentAndMaximum", "{0} / {1}"), Number(Value), Number(Max));
	}

	FText DisplayName(FRPGId Id, const UCharacterAsset* Definition)
	{
		const FText Name = Definition ? Definition->GetDisplayName() : FText();
		return Name.IsEmpty() ? FText::FromName(Id.Id) : Name;
	}

	FText RosterStatus(const UCharacterSubsystem& Characters, FRPGId Id)
	{
		if (Characters.GetCharacterRosterState(Id).bTemporarilyAway) { return LOCTEXT("Away", "Temporarily away"); }
		const ABaseCharacter* Player = Characters.GetPlayerCharacter();
		if (Player && Player->GetId() == Id) { return LOCTEXT("Controlled", "Controlled"); }
		return Characters.IsPartyMember(Id) ? LOCTEXT("InParty", "In party") : LOCTEXT("Standby", "Standby");
	}

	FText CombatStatus(const UCombatComponent* Combat)
	{
		if (!IsValid(Combat)) { return LOCTEXT("MissingValue", "—"); }
		if (Combat->IsCharacterReviving()) { return LOCTEXT("Reviving", "Reviving"); }
		if (Combat->IsCharacterStateDead()) { return LOCTEXT("Downed", "Downed"); }
		if (Combat->IsDeathRequested() || Combat->IsCharacterStateDying()) { return LOCTEXT("GoingDown", "Going down"); }
		return LOCTEXT("ActiveCombatState", "Active");
	}

}

void URPGCharacterRosterRow::SetCharacter(FRPGId Id, const FText& Name, const FText& Level, const FText& Status, bool bSelected)
{
	CharacterId = Id;
	RowName->SetText(Name);
	RowLevel->SetText(Level);
	RowStatus->SetText(Status);
	RowBackground->SetBrushColor(bSelected ? SelectedColor : PanelColor);
}

void URPGCharacterEquipmentRow::Present(FGameplayTag InSlot, FRPGId InItem, const FText& Title, const FText& Detail,
	UTexture2D* Icon, bool bSelectable, int32 InCopyIndex)
{
	EquipmentSlot = InSlot;
	ItemId = InItem;
	CopyIndex = InCopyIndex;
	RowTitle->SetText(Title);
	RowDetail->SetText(Detail);
	RowItemIcon->SetBrushFromTexture(Icon);
	RowItemIcon->SetVisibility(Icon ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	OwnerBadge->SetVisibility(ESlateVisibility::Collapsed);
	SetIsEnabled(bSelectable);
	SetFocused(false);
}

void URPGCharacterEquipmentRow::ShowOwner(const FText& Name, UTexture2D* Portrait)
{
	OwnerBadge->SetVisibility(ESlateVisibility::HitTestInvisible);
	OwnerPortrait->SetBrushFromTexture(Portrait);
	OwnerPortrait->SetVisibility(Portrait ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
	OwnerInitial->SetText(FText::FromString(Name.ToString().Left(1)));
	OwnerInitial->SetVisibility(Portrait ? ESlateVisibility::Hidden : ESlateVisibility::HitTestInvisible);
}

void URPGCharacterEquipmentRow::SetFocused(bool bFocused)
{
	RowBackground->SetBrushColor(bFocused ? SelectedColor : PanelColor);
}

void URPGCharacterSkillRow::SetFocused(bool bFocused)
{
	RowBackground->SetBrushColor(bFocused ? SelectedColor : PanelColor);
}

URPGCharacterMenuWidget::URPGCharacterMenuWidget(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
	bAllowSwitchingInput = false;
	bShowMouseCursor = true;
}

void URPGCharacterMenuWidget::NativeConstruct()
{
	{
		TGuardValue<bool> Guard(bRebuildingRows, true);
		Super::NativeConstruct();
	}
	BackButton->OnClicked.AddUniqueDynamic(static_cast<UWidgetBase*>(this), &UWidgetBase::RequestClose);
	if (bPresenting) { RestoreSelection(); }
}

void URPGCharacterMenuWidget::NativeDestruct()
{
	StopRoster();
	Super::NativeDestruct();
}

void URPGCharacterMenuWidget::RefreshRoster()
{
	UCharacterSubsystem* Source = FindCharacters(*this);
	if (!Source) { return; }

	if (!bPresenting)
	{
		bPresenting = true;
		Characters = Source;
		Source->OnCharacterRosterChanged.AddUniqueDynamic(this, &URPGCharacterMenuWidget::RefreshRoster);
		Source->OnPartyReady.AddUniqueDynamic(this, &URPGCharacterMenuWidget::RefreshRoster);
		if (const ABaseCharacter* Player = Source->GetPlayerCharacter(); Player && !SelectedId.IsValid()) { SelectedId = Player->GetId(); }
	}

	TArray<FRPGId> Unlocked = Source->GetUnlockedCharacterIds();
	Unlocked.Sort([](const FRPGId& A, const FRPGId& B) { return A.Id.LexicalLess(B.Id); });

	TArray<FRPGId> Rows;
	for (FRPGId PartyId : Source->GetPartyMembers())
	{
		if (Unlocked.RemoveSingle(PartyId) > 0) { Rows.Add(PartyId); }
	}
	Rows.Append(Unlocked);

	if (Rows != OrderedIds || RosterRows->GetChildrenCount() != Rows.Num())
	{
		TGuardValue<bool> Guard(bRebuildingRows, true);
		OrderedIds = MoveTemp(Rows);
		RosterRows->ClearChildren();
		RegisterNavigationRegion(TEXT("Characters"), RosterRows, ERPGNavigationRegionLayout::VerticalList);
		for (FRPGId Id : OrderedIds)
		{
			URPGCharacterRosterRow* Row = CreateWidget<URPGCharacterRosterRow>(this, RowClass);
			if (!Row) { continue; }
			Row->SetCharacter(Id, FText::FromName(Id.Id), FText(), FText(), false);
			Row->OnWidgetClicked.AddUniqueDynamic(this, &URPGCharacterMenuWidget::OpenCharacter);
			RosterRows->AddChildToVerticalBox(Row)->SetPadding(FMargin(0.f, 0.f, 0.f, 6.f));
		}
		RebuildNavigation();
		LoadDefinitions();
	}

	RestoreSelection();
}

void URPGCharacterMenuWidget::StopRoster()
{
	if (UCharacterSubsystem* Source = Characters.Get())
	{
		Source->OnCharacterRosterChanged.RemoveDynamic(this, &URPGCharacterMenuWidget::RefreshRoster);
		Source->OnPartyReady.RemoveDynamic(this, &URPGCharacterMenuWidget::RefreshRoster);
	}
	bPresenting = false;
	++LoadRevision;
	Characters.Reset();
	OrderedIds.Reset();
	Definitions.Reset();
}

void URPGCharacterMenuWidget::LoadDefinitions()
{
	Definitions.Reset();
	const uint64 Revision = ++LoadRevision;
	if (OrderedIds.IsEmpty()) { return; }

	URPGAssetLibrary::LoadAssetArrayByRPGIdsAsync(OrderedIds, {}, [WeakThis = TWeakObjectPtr<URPGCharacterMenuWidget>(this), Revision](TArray<URPGPrimaryAsset*> Assets)
	{
		URPGCharacterMenuWidget* Page = WeakThis.Get();
		if (!Page || !Page->bPresenting || Page->LoadRevision != Revision) { return; }
		for (URPGPrimaryAsset* Asset : Assets)
		{
			if (UCharacterAsset* Character = Cast<UCharacterAsset>(Asset)) { Page->Definitions.Add(Character->GetId(), Character); }
		}
		Page->UpdateRosterText();
	});
}

void URPGCharacterMenuWidget::RestoreSelection()
{
	if (!OrderedIds.Contains(SelectedId)) { SelectedId = OrderedIds.IsEmpty() ? FRPGId() : OrderedIds[0]; }
	for (UWidget* Child : RosterRows->GetAllChildren())
	{
		URPGCharacterRosterRow* Row = CastChecked<URPGCharacterRosterRow>(Child);
		if (Row->GetCharacterId() == SelectedId)
		{
			SetNavigationFocusByWidget(Row);
			RosterScroll->ScrollWidgetIntoView(Row, false);
			break;
		}
	}
	UpdateRosterText();
}

void URPGCharacterMenuWidget::UpdateRosterText()
{
	const UCharacterSubsystem* Source = Characters.Get();
	if (!Source) { return; }
	const bool bHasSelection = SelectedId.IsValid();
	EmptyRoster->SetVisibility(OrderedIds.IsEmpty() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	CharacterPreview->SetVisibility(bHasSelection ? ESlateVisibility::SelfHitTestInvisible : ESlateVisibility::Hidden);

	for (UWidget* Child : RosterRows->GetAllChildren())
	{
		URPGCharacterRosterRow* Row = CastChecked<URPGCharacterRosterRow>(Child);
		const FRPGId Id = Row->GetCharacterId();
		const FText Name = DisplayName(Id, Definitions.FindRef(Id).Get());
		const FText Level = FText::Format(LOCTEXT("RosterLevel", "Lv. {0}"), Number(Source->ReadCharacterStats(Id).Level, 0));
		const FText Status = RosterStatus(*Source, Id);
		const bool bSelected = Id == SelectedId;
		Row->SetCharacter(Id, Name, Level, Status, bSelected);
		if (bSelected)
		{
			PreviewName->SetText(Name);
			PreviewLevel->SetText(Level);
			PreviewStatus->SetText(Status);
		}
	}
}

void URPGCharacterMenuWidget::OnNavigationFocusChanged(UWidget* Current, UWidget* Previous)
{
	Super::OnNavigationFocusChanged(Current, Previous);
	URPGCharacterRosterRow* Row = Cast<URPGCharacterRosterRow>(Current);
	if (bRebuildingRows || !Row) { return; }

	SelectedId = Row->GetCharacterId();
	RosterScroll->ScrollWidgetIntoView(Row);
	UpdateRosterText();
}

void URPGCharacterMenuWidget::OpenCharacter(UInteractiveWidget* Widget)
{
	const URPGCharacterRosterRow* Row = Cast<URPGCharacterRosterRow>(Widget);
	const UCharacterSubsystem* Source = Characters.Get();
	if (!IsTop() || !Row || !Source || !DetailClass || !Source->GetCharacterRosterState(Row->GetCharacterId()).bUnlocked) { return; }

	SetNavigationFocusByWidget(Widget);
	FRPGUIOpenArgs Args;
	Args.ContextName = Row->GetCharacterId().Id;
	UIControlComponent->PushWidget(ERPGUILayer::Menu, DetailClass, Args);
}

URPGCharacterDetailWidget::URPGCharacterDetailWidget(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
	bShowMouseCursor = true;
	StaticNavigationRegions.Add({TEXT("EquipmentSlots"), FWidgetChild(nullptr, TEXT("EquipmentRows")), ERPGNavigationRegionLayout::VerticalList});
	StaticNavigationRegions.Add({TEXT("EquipmentChoices"), FWidgetChild(nullptr, TEXT("EquipmentChoices")), ERPGNavigationRegionLayout::VerticalList});
	StaticNavigationRegions.Add({TEXT("SkillSlots"), FWidgetChild(nullptr, TEXT("SkillSlots")), ERPGNavigationRegionLayout::VerticalList});
	StaticNavigationRegions.Add({TEXT("SkillChoices"), FWidgetChild(nullptr, TEXT("SkillChoices")), ERPGNavigationRegionLayout::VerticalList});
}

void URPGCharacterDetailWidget::NativeConstruct()
{
	Super::NativeConstruct();
	if (ARPGGameMode* Mode = ARPGGameMode::GetRPGGameMode(this))
	{
		Mode->OnPlayerActionAvailabilityChanged.AddUniqueDynamic(this, &URPGCharacterDetailWidget::RefreshActionAvailability);
	}
	StatsTab->OnClicked.AddUniqueDynamic(this, &URPGCharacterDetailWidget::ShowStats);
	EquipmentTab->OnClicked.AddUniqueDynamic(this, &URPGCharacterDetailWidget::ShowEquipment);
	SkillsTab->OnClicked.AddUniqueDynamic(this, &URPGCharacterDetailWidget::ShowSkills);
	BackButton->OnClicked.AddUniqueDynamic(static_cast<UWidgetBase*>(this), &UWidgetBase::Cancel);
	UpdateTabs();
}

void URPGCharacterDetailWidget::NativeDestruct()
{
	if (ARPGGameMode* Mode = ARPGGameMode::GetRPGGameMode(this))
	{
		Mode->OnPlayerActionAvailabilityChanged.RemoveAll(this);
	}
	StopCharacter();
	Super::NativeDestruct();
}

void URPGCharacterDetailWidget::RefreshActionAvailability()
{
	if (bEquipmentTabActive)
	{
		if (!CanChangeEquipment()) { CancelEquipmentChange(); }
		RefreshEquipment();
	}
	if (bSkillTabActive)
	{
		const bool bAllowed = UPlayerActionLibrary::GetPlayerActionAvailability(GetOwningPlayer(), RPGPlayerActions::EditSkills).bAllowed;
		if (!bAllowed && EditingSkillSlot.IsValid()) { CloseSkillPicker(); }
		else { RebuildSkillRows(); }
	}
}

void URPGCharacterDetailWidget::RefreshCharacter()
{
	UCharacterSubsystem* Source = FindCharacters(*this);
	const FRPGId Id = GetCharacterId();
	if (!Source || !Id.IsValid()) { return; }
	if (!Source->GetCharacterRosterState(Id).bUnlocked)
	{
		RequestClose();
		return;
	}
	if (!bPresenting)
	{
		bPresenting = true;
		Characters = Source;
		Source->OnCharacterRosterChanged.AddUniqueDynamic(this, &URPGCharacterDetailWidget::RefreshCharacter);
		Source->OnPartyReady.AddUniqueDynamic(this, &URPGCharacterDetailWidget::RefreshCharacter);
		CharacterName->SetText(DisplayName(Id, nullptr));
		LoadDefinition();
	}

	const FCharacterStatSnapshot Stats = Source->ReadCharacterStats(Id);
	WatchStats(Stats);
	UpdateTabs();
}

void URPGCharacterDetailWidget::StopCharacter()
{
	if (UCharacterSubsystem* Source = Characters.Get())
	{
		Source->OnCharacterRosterChanged.RemoveDynamic(this, &URPGCharacterDetailWidget::RefreshCharacter);
		Source->OnPartyReady.RemoveDynamic(this, &URPGCharacterDetailWidget::RefreshCharacter);
	}
	WatchStats({});
	Characters.Reset();
	bPresenting = false;
	StopEquipmentPresentation();
	StopSkillPresentation();
	bHasEquipment = false;
	bDefinitionLoading = false;
	Definition = nullptr;
	++DefinitionRevision;
}

void URPGCharacterDetailWidget::WatchStats(const FCharacterStatSnapshot& Stats)
{
	if (ULevelAttributeSet* Previous = LevelSet.Get())
	{
		Previous->OnLevelChanged.RemoveDynamic(this, &URPGCharacterDetailWidget::OnStatChanged);
		Previous->OnCurrentExpChanged.RemoveDynamic(this, &URPGCharacterDetailWidget::OnStatChanged);
		Previous->OnExpToNextLevelChanged.RemoveDynamic(this, &URPGCharacterDetailWidget::OnStatChanged);
	}
	if (UCombatAttributeSet* Previous = CombatSet.Get())
	{
		Previous->OnHealthChanged.RemoveDynamic(this, &URPGCharacterDetailWidget::OnStatChanged);
		Previous->OnMaxHealthChanged.RemoveDynamic(this, &URPGCharacterDetailWidget::OnStatChanged);
		Previous->OnSpiritEnergyChanged.RemoveDynamic(this, &URPGCharacterDetailWidget::OnStatChanged);
		Previous->OnMaxSpiritEnergyChanged.RemoveDynamic(this, &URPGCharacterDetailWidget::OnStatChanged);
		Previous->OnAttackChanged.RemoveDynamic(this, &URPGCharacterDetailWidget::OnStatChanged);
		Previous->OnDefenseChanged.RemoveDynamic(this, &URPGCharacterDetailWidget::OnStatChanged);
	}
	if (UCombatComponent* Previous = Combat.Get()) { Previous->OnCombatAvailabilityChanged.Remove(CombatChangedHandle); }

	LevelSet = Stats.LiveLevelSet;
	CombatSet = Stats.LiveCombatSet;
	Combat = Stats.LiveCombat;
	if (ULevelAttributeSet* Live = LevelSet.Get())
	{
		Live->OnLevelChanged.AddUniqueDynamic(this, &URPGCharacterDetailWidget::OnStatChanged);
		Live->OnCurrentExpChanged.AddUniqueDynamic(this, &URPGCharacterDetailWidget::OnStatChanged);
		Live->OnExpToNextLevelChanged.AddUniqueDynamic(this, &URPGCharacterDetailWidget::OnStatChanged);
	}
	if (UCombatAttributeSet* Live = CombatSet.Get())
	{
		Live->OnHealthChanged.AddUniqueDynamic(this, &URPGCharacterDetailWidget::OnStatChanged);
		Live->OnMaxHealthChanged.AddUniqueDynamic(this, &URPGCharacterDetailWidget::OnStatChanged);
		Live->OnSpiritEnergyChanged.AddUniqueDynamic(this, &URPGCharacterDetailWidget::OnStatChanged);
		Live->OnMaxSpiritEnergyChanged.AddUniqueDynamic(this, &URPGCharacterDetailWidget::OnStatChanged);
		Live->OnAttackChanged.AddUniqueDynamic(this, &URPGCharacterDetailWidget::OnStatChanged);
		Live->OnDefenseChanged.AddUniqueDynamic(this, &URPGCharacterDetailWidget::OnStatChanged);
	}
	CombatChangedHandle.Reset();
	if (UCombatComponent* Live = Combat.Get()) { CombatChangedHandle = Live->OnCombatAvailabilityChanged.AddUObject(this, &URPGCharacterDetailWidget::UpdateStats); }
}

void URPGCharacterDetailWidget::OnStatChanged(float Value)
{
	UpdateStats();
}

void URPGCharacterDetailWidget::UpdateStats()
{
	const UCharacterSubsystem* Source = Characters.Get();
	if (!Source) { return; }

	const FRPGId Id = GetCharacterId();
	const FCharacterStatSnapshot Stats = Source->ReadCharacterStats(Id);
	CharacterStatus->SetText(RosterStatus(*Source, Id));
	StatSource->SetText(Stats.bLive ? LOCTEXT("LiveValues", "Current values") : LOCTEXT("BaseValues", "Saved base values"));
	LevelValue->SetText(Number(Stats.Level, 0));
	ExperienceValue->SetText(Ratio(Stats.Experience, Stats.ExperienceThreshold));
	HealthValue->SetText(Ratio(Stats.Health, Stats.MaxHealth));
	SpiritValue->SetText(Ratio(Stats.SpiritEnergy, Stats.MaxSpiritEnergy));
	AttackValue->SetText(Number(Stats.Attack));
	DefenseValue->SetText(Number(Stats.Defense));
	CombatStateValue->SetText(CombatStatus(Stats.LiveCombat));

	const float Threshold = Stats.ExperienceThreshold.Get(0.f);
	const float Experience = Stats.Experience.Get(-1.f);
	const bool bShowExperience = FMath::IsFinite(Experience) && Experience >= 0.f && FMath::IsFinite(Threshold) && Threshold > 0.f;
	ExperienceBar->SetVisibility(bShowExperience ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	ExperienceBar->SetPercent(bShowExperience ? FMath::Clamp(Experience / Threshold, 0.f, 1.f) : 0.f);
}

void URPGCharacterDetailWidget::HandlePageSwitchInput(EUINavigation Direction)
{
	Super::HandlePageSwitchInput(Direction);
	UpdateTabs();
}

void URPGCharacterDetailWidget::Cancel_Implementation()
{
	if (IsTop() && EditingSkillSlot.IsValid())
	{
		CloseSkillPicker();
		return;
	}
	if (IsTop() && EditingSlot.IsValid())
	{
		EquipmentFeedback = FText::GetEmpty();
		CloseEquipmentPicker();
		return;
	}
	Super::Cancel_Implementation();
}

void URPGCharacterDetailWidget::ShowStats()
{
	if (!IsTop()) { return; }
	SwitchWidgetByIndex(0);
	UpdateTabs();
}

void URPGCharacterDetailWidget::ShowEquipment()
{
	if (!IsTop()) { return; }
	SwitchWidgetByIndex(1);
	UpdateTabs();
}

void URPGCharacterDetailWidget::ShowSkills()
{
	if (!IsTop()) { return; }
	SwitchWidgetByIndex(2);
	UpdateTabs();
}

void URPGCharacterDetailWidget::UpdateTabs()
{
	if (!WidgetSwitcher) { return; }
	const int32 Active = WidgetSwitcher->GetActiveWidgetIndex();
	StatsTab->SetBackgroundColor(Active == 0 ? SelectedColor : PanelColor);
	EquipmentTab->SetBackgroundColor(Active == 1 ? SelectedColor : PanelColor);
	SkillsTab->SetBackgroundColor(Active == 2 ? SelectedColor : PanelColor);
	UpdateStats();
	const bool bEquipmentActive = Active == 1;
	if (bEquipmentTabActive != bEquipmentActive)
	{
		bEquipmentTabActive = bEquipmentActive;
		FocusedEquipmentSlot = {};
		EquipmentFeedback = FText::GetEmpty();
		if (EditingSlot.IsValid()) { CloseEquipmentPicker(); }
		RebuildEquipmentRows();
	}
	if (bEquipmentTabActive) { RefreshEquipment(); }
	UpdateSkillTab(Active == 2);
}

void URPGCharacterDetailWidget::LoadDefinition()
{
	const FRPGId Id = GetCharacterId();
	const uint64 Revision = ++DefinitionRevision;
	bDefinitionLoading = true;
	URPGAssetLibrary::LoadAssetByRPGIdAsync(Id, {}, [WeakThis = TWeakObjectPtr<URPGCharacterDetailWidget>(this), Id, Revision](URPGPrimaryAsset* Asset)
	{
		URPGCharacterDetailWidget* Page = WeakThis.Get();
		if (!Page || !Page->bPresenting || Page->DefinitionRevision != Revision || Page->GetCharacterId() != Id) { return; }
		Page->bDefinitionLoading = false;
		Page->Definition = Cast<UCharacterAsset>(Asset);
		Page->CharacterName->SetText(DisplayName(Id, Page->Definition));
		Page->RebuildEquipmentRows();
	});
}

#undef LOCTEXT_NAMESPACE
