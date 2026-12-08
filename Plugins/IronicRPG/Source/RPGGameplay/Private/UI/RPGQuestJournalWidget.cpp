// Copyright Ironic Studio. All Rights Reserved.

#include "UI/RPGQuestJournalWidget.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/GameInstance.h"
#include "Subsystems/GameInstanceSubsystem.h"

#define LOCTEXT_NAMESPACE "RPGQuestJournalWidget"

namespace
{
	const FLinearColor RowColor(0.044f, 0.058f, 0.078f);
	const FLinearColor SelectedColor(0.085f, 0.132f, 0.163f);
	const FLinearColor StatusColor(0.93f, 0.79f, 0.55f);
	const FLinearColor CompletedColor(0.55f, 0.83f, 0.69f);

	void SetOptionalText(UTextBlock& Text, const FText& Value)
	{
		Text.SetText(Value);
		Text.SetVisibility(Value.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}
}

void URPGQuestJournalRow::SetQuest(const FQuestJournalEntry& Quest, bool bSelected)
{
	QuestId = Quest.QuestId;
	RowTitle->SetText(Quest.Title);
	RowStatus->SetText(Quest.Status);
	RowStatus->SetColorAndOpacity(FSlateColor(Quest.bCompleted ? CompletedColor : StatusColor));
	RowSurface->SetBrushColor(bSelected ? SelectedColor : RowColor);
}

URPGQuestJournalWidget::URPGQuestJournalWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bShowMouseCursor = true;
}

void URPGQuestJournalWidget::NativeConstruct()
{
	Super::NativeConstruct();

	PreviousCategoryButton->OnClicked.AddUniqueDynamic(this, &URPGQuestJournalWidget::PreviousCategory);
	NextCategoryButton->OnClicked.AddUniqueDynamic(this, &URPGQuestJournalWidget::NextCategory);
	CloseButton->OnClicked.AddUniqueDynamic(this, &URPGQuestJournalWidget::CloseJournal);

	Categories.Reset();
	for (FGameplayTag Tag : CategoryTags)
	{
		if (Tag.IsValid()) { Categories.AddUnique(Tag); }
	}
	PreviousCategoryButton->SetVisibility(HandlesPageSwitchInput() ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	NextCategoryButton->SetVisibility(HandlesPageSwitchInput() ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	RegisterNavigationRegion(TEXT("Quests"), QuestRows, ERPGNavigationRegionLayout::VerticalList);

	if (UGameInstance* Game = GetGameInstance())
	{
		Game->ForEachSubsystem<UGameInstanceSubsystem>([this](UGameInstanceSubsystem* Subsystem)
		{
			if (JournalSource.IsValid()) { return; }
			if (auto* Source = Cast<IQuestJournalProvider>(Subsystem))
			{
				JournalSource = Subsystem;
				JournalChangedHandle = Source->OnQuestJournalChanged().AddUObject(this, &URPGQuestJournalWidget::RefreshJournal);
			}
		});
	}
	RefreshJournal();
}

void URPGQuestJournalWidget::NativeDestruct()
{
	if (auto* Source = Cast<IQuestJournalProvider>(JournalSource.Get()))
	{
		Source->OnQuestJournalChanged().Remove(JournalChangedHandle);
	}
	JournalChangedHandle.Reset();
	JournalSource.Reset();
	Super::NativeDestruct();
}

bool URPGQuestJournalWidget::HandlesPageSwitchInput() const
{
	return Categories.Num() > 1;
}

void URPGQuestJournalWidget::HandlePageSwitchInput(EUINavigation Direction)
{
	if (!IsTop() || !HandlesPageSwitchInput() || (Direction != EUINavigation::Left && Direction != EUINavigation::Right)) { return; }

	const int32 Num = Categories.Num();
	CategoryIndex = (CategoryIndex + (Direction == EUINavigation::Left ? -1 : 1) + Num) % Num;
	RefreshRows();
}

void URPGQuestJournalWidget::PreviousCategory() { HandlePageSwitchInput(EUINavigation::Left); }
void URPGQuestJournalWidget::NextCategory() { HandlePageSwitchInput(EUINavigation::Right); }
void URPGQuestJournalWidget::CloseJournal() { if (IsTop()) { Cancel(); } }

void URPGQuestJournalWidget::RefreshJournal()
{
	const auto* Source = Cast<IQuestJournalProvider>(JournalSource.Get());
	Journal = Source ? Source->ReadQuestJournal() : TArray<FQuestJournalEntry>();

	if (!Categories.IsEmpty() && !Categories.IsValidIndex(CategoryIndex))
	{
		CategoryIndex = Categories.IndexOfByPredicate([this](FGameplayTag Tag)
		{
			return Journal.ContainsByPredicate([this, Tag](const auto& Quest) { return MatchesCategory(Quest, Tag); });
		});
		if (CategoryIndex == INDEX_NONE) { CategoryIndex = 0; }
	}
	RefreshRows();
}

bool URPGQuestJournalWidget::MatchesCategory(const FQuestJournalEntry& Quest, FGameplayTag Tag) const
{
	return !Tag.IsValid() || Quest.Category.MatchesTag(Tag);
}

FText URPGQuestJournalWidget::GetCategoryLabel() const
{
	if (!Categories.IsValidIndex(CategoryIndex)) { return LOCTEXT("AllQuests", "All quests"); }
	const FGameplayTag Category = Categories[CategoryIndex];
	if (const FText* Label = CategoryDisplayNames.Find(Category); Label && !Label->IsEmpty()) { return *Label; }
	FString Label = Category.ToString();
	int32 Separator;
	if (Label.FindLastChar(TEXT('.'), Separator)) { Label.RightChopInline(Separator + 1); }
	return FText::FromString(Label);
}

void URPGQuestJournalWidget::RefreshRows()
{
	CategoryLabel->SetText(GetCategoryLabel());
	const FGameplayTag Category = Categories.IsValidIndex(CategoryIndex) ? Categories[CategoryIndex] : FGameplayTag();
	TArray<FRPGId> Filtered;
	for (const FQuestJournalEntry& Quest : Journal)
	{
		if (MatchesCategory(Quest, Category)) { Filtered.Add(Quest.QuestId); }
	}

	if (!Filtered.Contains(SelectedQuestId))
	{
		SelectedQuestId = Filtered.IsEmpty() ? FRPGId() : Filtered[0];
		DetailScroll->ScrollToStart();
	}
	if (VisibleQuestIds != Filtered || QuestRows->GetChildrenCount() != Filtered.Num())
	{
		TGuardValue<bool> Guard(bRefreshingRows, true);
		VisibleQuestIds = MoveTemp(Filtered);
		QuestRows->ClearChildren();
		for (int32 Index = 0; Index < VisibleQuestIds.Num(); ++Index)
		{
			if (URPGQuestJournalRow* Row = CreateWidget<URPGQuestJournalRow>(this, RowClass))
			{
				Row->OnWidgetClicked.AddUniqueDynamic(this, &URPGQuestJournalWidget::SelectRow);
				QuestRows->AddChildToVerticalBox(Row)->SetPadding(FMargin(0.f, 0.f, 0.f, 7.f));
			}
		}
		RebuildNavigation();
		const int32 SelectedIndex = VisibleQuestIds.IndexOfByKey(SelectedQuestId);
		if (UWidget* Row = QuestRows->GetChildAt(SelectedIndex))
		{
			SetNavigationFocusByWidget(Row);
			QuestScroll->ScrollWidgetIntoView(Row, false);
		}
	}
	const FText EmptyText = Journal.IsEmpty() ? LOCTEXT("EmptyJournal", "No quests accepted yet.") :
		LOCTEXT("EmptyCategory", "No quests in this category.");
	SetOptionalText(*EmptyLabel, VisibleQuestIds.IsEmpty() ? EmptyText : FText::GetEmpty());
	RefreshSelection();
}

void URPGQuestJournalWidget::RefreshSelection()
{
	const FQuestJournalEntry* Selected = nullptr;
	for (int32 Index = 0; Index < VisibleQuestIds.Num(); ++Index)
	{
		const FRPGId Id = VisibleQuestIds[Index];
		const auto* Entry = Journal.FindByPredicate([Id](const FQuestJournalEntry& Quest) { return Quest.QuestId == Id; });
		if (!Entry) { continue; }
		const bool bSelected = Id == SelectedQuestId;
		if (auto* Row = Cast<URPGQuestJournalRow>(QuestRows->GetChildAt(Index))) { Row->SetQuest(*Entry, bSelected); }
		if (bSelected) { Selected = Entry; }
	}

	DetailScroll->SetVisibility(Selected ? ESlateVisibility::Visible : ESlateVisibility::Hidden);
	if (!Selected) { return; }
	DetailTitle->SetText(Selected->Title);
	DetailStatus->SetText(Selected->Status);
	DetailStatus->SetColorAndOpacity(FSlateColor(Selected->bCompleted ? CompletedColor : StatusColor));
	SetOptionalText(*DetailDescription, Selected->Description);
	SetOptionalText(*DetailStage, Selected->Stage);
	SetOptionalText(*ObjectiveHeading, Selected->Objectives.IsEmpty() ? FText::GetEmpty() : LOCTEXT("Objectives", "Objectives"));
	SetOptionalText(*DetailObjectives, Selected->Objectives);
}

void URPGQuestJournalWidget::OnNavigationFocusChanged(UWidget* Current, UWidget* Previous)
{
	Super::OnNavigationFocusChanged(Current, Previous);
	const auto* Row = Cast<URPGQuestJournalRow>(Current);
	if (bRefreshingRows || !Row || !Row->GetQuestId().IsValid()) { return; }
	SelectedQuestId = Row->GetQuestId();
	QuestScroll->ScrollWidgetIntoView(Current);
	DetailScroll->ScrollToStart();
	RefreshSelection();
}

void URPGQuestJournalWidget::SelectRow(UInteractiveWidget* Row)
{
	if (IsTop()) { SetNavigationFocusByWidget(Row); }
}

#undef LOCTEXT_NAMESPACE
