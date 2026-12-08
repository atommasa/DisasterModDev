// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Quests/QuestJournal.h"
#include "Widgets/Contents/InteractiveWidget.h"
#include "Widgets/MenuBase.h"
#include "RPGQuestJournalWidget.generated.h"

class UBorder;
class UButton;
class UGameInstanceSubsystem;
class UScrollBox;
class UTextBlock;
class UVerticalBox;

UCLASS()
class RPGGAMEPLAY_API URPGQuestJournalRow : public UInteractiveWidget
{
	GENERATED_BODY()

public:
	void SetQuest(const FQuestJournalEntry& Quest, bool bSelected);
	FRPGId GetQuestId() const { return QuestId; }

private:
	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UBorder> RowSurface;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> RowTitle;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> RowStatus;

	FRPGId QuestId;
};

UCLASS()
class RPGGAMEPLAY_API URPGQuestJournalWidget : public UMenuBase
{
	GENERATED_BODY()

public:
	URPGQuestJournalWidget(const FObjectInitializer& ObjectInitializer);

	virtual bool HandlesPageSwitchInput() const override;
	virtual void HandlePageSwitchInput(EUINavigation Direction) override;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void OnNavigationFocusChanged(UWidget* Current, UWidget* Previous) override;

private:
	void RefreshJournal();
	void RefreshRows();
	void RefreshSelection();
	FText GetCategoryLabel() const;
	bool MatchesCategory(const FQuestJournalEntry& Quest, FGameplayTag Tag) const;

	UFUNCTION()
	void SelectRow(UInteractiveWidget* Row);

	UFUNCTION()
	void PreviousCategory();

	UFUNCTION()
	void NextCategory();

	UFUNCTION()
	void CloseJournal();

private:
	// The order in this array is also the order used by the page input.
	UPROPERTY(EditDefaultsOnly, Category="Quest Journal", meta=(Categories="Quest.Category"))
	TArray<FGameplayTag> CategoryTags;

	UPROPERTY(EditDefaultsOnly, Category="Quest Journal", meta=(Categories="Quest.Category"))
	TMap<FGameplayTag, FText> CategoryDisplayNames;

	UPROPERTY(EditDefaultsOnly, Category="Quest Journal")
	TSubclassOf<URPGQuestJournalRow> RowClass;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> CategoryLabel;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UButton> PreviousCategoryButton;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UButton> NextCategoryButton;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UButton> CloseButton;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UScrollBox> QuestScroll;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UVerticalBox> QuestRows;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> EmptyLabel;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UScrollBox> DetailScroll;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> DetailTitle;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> DetailStatus;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> DetailDescription;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> DetailStage;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> ObjectiveHeading;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> DetailObjectives;

	TWeakObjectPtr<UGameInstanceSubsystem> JournalSource;
	FDelegateHandle JournalChangedHandle;
	TArray<FQuestJournalEntry> Journal;
	TArray<FGameplayTag> Categories;
	TArray<FRPGId> VisibleQuestIds;
	int32 CategoryIndex = INDEX_NONE;
	FRPGId SelectedQuestId;
	bool bRefreshingRows = false;
};
