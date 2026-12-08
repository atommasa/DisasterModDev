// Copyright Ironic Studio. All Rights Reserved.

#include "UI/RPGInventoryWidget.h"
#include "RPGGameMode.h"

#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/Image.h"
#include "Components/TextBlock.h"
#include "Components/UIControlComponent.h"
#include "Engine/Texture2D.h"
#include "GameFramework/PlayerController.h"
#include "Items/ItemAsset.h"

#define LOCTEXT_NAMESPACE "RPGInventory"

namespace
{
	const FName ItemsRegionId(TEXT("Items"));

	template <class ItemType>
	class SInventoryTileView : public STileView<ItemType>
	{
	public:
		int32 GetColumnCount() const { return this->GetNumItemsPerLine(); }
	};
}

URPGInventoryTileView::URPGInventoryTileView(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
	bIsFocusable = false;
}

int32 URPGInventoryTileView::GetColumnCount() const
{
	return MyTileView ? StaticCastSharedPtr<SInventoryTileView<UObject*>>(MyTileView)->GetColumnCount() : 1;
}

bool URPGInventoryTileView::NavigateSelection(EUINavigation Direction, bool bCanWrap)
{
	const int32 Index = GetIndexForItem(GetSelectedItem<UObject>());
	const bool bVertical = Direction == EUINavigation::Up || Direction == EUINavigation::Down;
	if (Index == INDEX_NONE || (!bVertical && Direction != EUINavigation::Left && Direction != EUINavigation::Right))
	{
		return false;
	}

	const int32 Columns = FMath::Max(1, GetColumnCount());
	const int32 LastIndex = GetNumItems() - 1;
	const int32 Row = Index / Columns;
	const int32 Column = Index % Columns;
	const int32 LastRow = LastIndex / Columns;
	const int32 LastColumnInRow = FMath::Min(Columns - 1, LastIndex - Row * Columns);
	const int32 LastPosition = bVertical ? LastRow : LastColumnInRow;
	const bool bTowardsStart = Direction == EUINavigation::Up || Direction == EUINavigation::Left;
	int32 NextPosition = (bVertical ? Row : Column) + (bTowardsStart ? -1 : 1);
	if (NextPosition < 0 || NextPosition > LastPosition)
	{
		if (!bCanWrap)
		{
			return false;
		}
		NextPosition = bTowardsStart ? LastPosition : 0;
	}

	const int32 NextRowStart = (bVertical ? NextPosition : Row) * Columns;
	const int32 NextColumn = bVertical ? Column : NextPosition;
	// Preserve the column when possible, and use the last tile when the destination row is incomplete.
	const int32 NextIndex = NextRowStart + FMath::Min(NextColumn, LastIndex - NextRowStart);
	if (NextIndex == Index)
	{
		return false;
	}
	SetSelectedIndex(NextIndex);
	ScrollIndexIntoView(NextIndex);
	return true;
}

TSharedRef<STableViewBase> URPGInventoryTileView::RebuildListWidget()
{
	return ConstructTileView<SInventoryTileView>();
}

void URPGItemTileWidget::NativeOnListItemObjectSet(UObject* ListItemObject)
{
	if (Entry)
	{
		Entry->OnChanged.RemoveDynamic(this, &URPGItemTileWidget::RefreshEntry);
	}
	Entry = Cast<UItemListEntry>(ListItemObject);
	if (Entry)
	{
		Entry->OnChanged.AddUniqueDynamic(this, &URPGItemTileWidget::RefreshEntry);
	}
	RefreshEntry();
	ApplySelection(IsListItemSelected());
	IUserObjectListEntry::NativeOnListItemObjectSet(ListItemObject);
}

void URPGItemTileWidget::NativeOnEntryReleased()
{
	if (Entry)
	{
		Entry->OnChanged.RemoveDynamic(this, &URPGItemTileWidget::RefreshEntry);
		Entry = nullptr;
	}
	RefreshEntry();
	ApplySelection(false);
	IUserObjectListEntry::NativeOnEntryReleased();
}

void URPGItemTileWidget::NativeOnItemSelectionChanged(bool bIsSelected)
{
	ApplySelection(bIsSelected);
	IUserObjectListEntry::NativeOnItemSelectionChanged(bIsSelected);
}

void URPGItemTileWidget::ApplySelection(bool bSelected)
{
	TileBackground->SetBrushColor(bSelected ? FLinearColor(0.10f, 0.25f, 0.34f) : FLinearColor(0.045f, 0.067f, 0.093f));
}

void URPGItemTileWidget::RefreshEntry()
{
	UTexture2D* Icon = Entry ? Entry->Icon.Get() : nullptr;
	ItemIcon->SetBrushFromTexture(Icon);
	ItemIcon->SetVisibility(Icon ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Hidden);
	ItemName->SetText(Entry ? Entry->DisplayName : FText::GetEmpty());
	ItemQuantity->SetText(Entry && Entry->Quantity > 1 ? FText::Format(LOCTEXT("TileQuantity", "×{0}"), Entry->Quantity) : FText::GetEmpty());
}

URPGInventoryWidget::URPGInventoryWidget(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
	bShowMouseCursor = true;
	DefaultFocusNavigationId = TEXT("ItemGrid");
	StaticNavigationRegions = {
		{ItemsRegionId, FWidgetChild(nullptr, TEXT("ItemGridPanel")), ERPGNavigationRegionLayout::Manual, true},
		{TEXT("Categories"), FWidgetChild(nullptr, TEXT("Categories")), ERPGNavigationRegionLayout::Manual},
		{TEXT("ItemActions"), FWidgetChild(nullptr, TEXT("ItemDetails")), ERPGNavigationRegionLayout::VerticalList},
		{TEXT("Header"), FWidgetChild(nullptr, TEXT("InventoryHeader")), ERPGNavigationRegionLayout::Manual}
	};
}

void URPGInventoryWidget::NativeConstruct()
{
	if (PreviousCategoryButton)
	{
		PreviousCategoryButton->SetVisibility(ESlateVisibility::Collapsed);
	}
	if (NextCategoryButton)
	{
		NextCategoryButton->SetVisibility(ESlateVisibility::Collapsed);
	}
	Super::NativeConstruct();
	if (ARPGGameMode* Mode = ARPGGameMode::GetRPGGameMode(this))
	{
		Mode->OnPlayerActionAvailabilityChanged.AddUniqueDynamic(this, &URPGInventoryWidget::RefreshActionAvailability);
	}
	Model = NewObject<UItemListModel>(this);
	Model->OnEntriesUpdated.AddUObject(this, &URPGInventoryWidget::RefreshList);
	ItemGrid->OnItemSelectionChanged().AddUObject(this, &URPGInventoryWidget::HandleSelectionChanged);
	UseButtonBackground = UseButton->GetBackgroundColor();
	UseButton->OnClicked.AddUniqueDynamic(this, &URPGInventoryWidget::HandleUseClicked);
	UseButton->OnHovered.AddUniqueDynamic(this, &URPGInventoryWidget::HandleUseHovered);
	if (CategoryActionButton)
	{
		CategoryActionButtonBackground = CategoryActionButton->GetBackgroundColor();
		CategoryActionButton->OnClicked.AddUniqueDynamic(this, &URPGInventoryWidget::HandleCategoryActionClicked);
		CategoryActionButton->OnHovered.AddUniqueDynamic(this, &URPGInventoryWidget::HandleCategoryActionHovered);
	}
	CloseButton->OnClicked.AddUniqueDynamic(this, &URPGInventoryWidget::HandleCloseClicked);
	SetUseFeedback(FText::GetEmpty());
	RefreshList();
	OnInventoryOpened();
}

void URPGInventoryWidget::NativeDestruct()
{
	if (ARPGGameMode* Mode = ARPGGameMode::GetRPGGameMode(this))
	{
		Mode->OnPlayerActionAvailabilityChanged.RemoveAll(this);
	}
	StopInventoryPresentation();
	ItemGrid->OnItemSelectionChanged().RemoveAll(this);
	UseButton->OnClicked.RemoveDynamic(this, &URPGInventoryWidget::HandleUseClicked);
	UseButton->OnHovered.RemoveDynamic(this, &URPGInventoryWidget::HandleUseHovered);
	if (CategoryActionButton)
	{
		CategoryActionButton->OnClicked.RemoveDynamic(this, &URPGInventoryWidget::HandleCategoryActionClicked);
		CategoryActionButton->OnHovered.RemoveDynamic(this, &URPGInventoryWidget::HandleCategoryActionHovered);
	}
	CloseButton->OnClicked.RemoveDynamic(this, &URPGInventoryWidget::HandleCloseClicked);
	Super::NativeDestruct();
}

void URPGInventoryWidget::StopInventoryPresentation()
{
	if (!Model)
	{
		return;
	}
	Model->OnEntriesUpdated.RemoveAll(this);
	Model->Reset();
	Model = nullptr;
	FTSTicker::RemoveTicker(RefreshHandle);
	RefreshHandle.Reset();
	OnInventoryClosed();
	ActiveCategory = {};
	SetDetailItem(nullptr);
	ItemGrid->ClearListItems();
	SetItemActionsOpen(false);
}

void URPGInventoryWidget::QueueInventoryRefresh()
{
	if (!Model || RefreshHandle.IsValid())
	{
		return;
	}
	RefreshHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateWeakLambda(this, [this](float)
	{
		RefreshHandle.Reset();
		OnInventoryRefreshRequested();
		return false;
	}));
}

void URPGInventoryWidget::SetInventorySnapshot(const TMap<FRPGId, int32>& Owned, const TMap<FRPGId, int32>& Available,
	const TArray<FItemInstanceData>& Instances)
{
	if (!Model)
	{
		return;
	}
	TArray<FItemListRecord> Records;
	Records.Reserve(Owned.Num() + Instances.Num());
	for (const TPair<FRPGId, int32>& Count : Owned)
	{
		FItemListRecord& Record = Records.AddDefaulted_GetRef();
		Record.ItemId = Count.Key;
		Record.Quantity = Count.Value;
		Record.AvailableQuantity = Available.FindRef(Count.Key);
	}
	for (const FItemInstanceData& Instance : Instances)
	{
		FItemListRecord& Record = Records.AddDefaulted_GetRef();
		Record.ItemId = Instance.ItemId;
		Record.InstanceId = Instance.InstanceId;
		Record.InteractionTag = Instance.InteractionTag;
	}
	Records.Sort([](const FItemListRecord& A, const FItemListRecord& B)
	{
		return A.ItemId == B.ItemId ? A.InstanceId < B.InstanceId : A.ItemId.Id.LexicalLess(B.ItemId.Id);
	});
	Model->SetRecords(MoveTemp(Records));
}

UItemListEntry* URPGInventoryWidget::GetSelectedItem() const
{
	return ItemGrid ? ItemGrid->GetSelectedItem<UItemListEntry>() : nullptr;
}

void URPGInventoryWidget::RefreshList()
{
	RefreshListForCategory(ActiveCategory);
}

FText URPGInventoryWidget::GetCategoryDisplayName(FGameplayTag CategoryTag) const
{
	if (!CategoryTag.IsValid())
	{
		return bShowAllItems ? LOCTEXT("AllCategories", "All items") : FText::GetEmpty();
	}
	if (const FText* DisplayName = CategoryDisplayNames.Find(CategoryTag); DisplayName && !DisplayName->IsEmpty())
	{
		return *DisplayName;
	}

	FString Name = CategoryTag.ToString();
	int32 Separator;
	if (Name.FindLastChar(TEXT('.'), Separator))
	{
		Name.RightChopInline(Separator + 1);
	}
	return FText::FromString(FName::NameToDisplayString(Name, false));
}

FGameplayTag URPGInventoryWidget::ResolveCategory(FGameplayTag RequestedCategory, const TSet<FGameplayTag>& AvailableCategories) const
{
	if (RequestedCategory.IsValid() && AvailableCategories.Contains(RequestedCategory))
	{
		return RequestedCategory;
	}
	if (bShowAllItems || Categories.IsEmpty() || (!bShowEmptyCategories && Model->HasPendingDefinitions()))
	{
		return {};
	}
	for (const TPair<FGameplayTag, FText>& Category : CategoryDisplayNames)
	{
		if (AvailableCategories.Contains(Category.Key))
		{
			return Category.Key;
		}
	}
	return Categories[0];
}

void URPGInventoryWidget::RefreshListForCategory(FGameplayTag RequestedCategory)
{
	const FGameplayTag PreviousCategory = ActiveCategory;
	UItemListEntry* Previous = GetSelectedItem();
	const int32 PreviousIndex = Previous ? ItemGrid->GetIndexForItem(Previous) : 0;
	TSet<FGameplayTag> DistinctCategories;
	for (const UItemListEntry* Entry : Model->GetEntries())
	{
		for (FGameplayTag Tag : Entry->CategoryTags)
		{
			DistinctCategories.Add(Tag);
		}
	}
	if (bShowEmptyCategories)
	{
		for (const TPair<FGameplayTag, FText>& Category : CategoryDisplayNames)
		{
			if (Category.Key.IsValid())
			{
				DistinctCategories.Add(Category.Key);
			}
		}
	}
	Categories = DistinctCategories.Array();
	Categories.Sort([](FGameplayTag A, FGameplayTag B) { return A.GetTagName().LexicalLess(B.GetTagName()); });
	ActiveCategory = ResolveCategory(RequestedCategory, DistinctCategories);
	if (bShowAllItems)
	{
		Categories.Insert(FGameplayTag(), 0);
	}
	const FText DisplayName = GetCategoryDisplayName(ActiveCategory);
	CategoryLabel->SetText(DisplayName);
	if (bItemActionsOpen && PreviousCategory != ActiveCategory)
	{
		SetItemActionsOpen(false);
	}

	TArray<UObject*> Visible;
	for (UItemListEntry* Entry : Model->GetEntries())
	{
		if (ActiveCategory.IsValid() ? Entry->CategoryTags.HasTag(ActiveCategory) : bShowAllItems)
		{
			Visible.Add(Entry);
		}
	}
	EmptyLabel->SetVisibility(Visible.IsEmpty() ? ESlateVisibility::HitTestInvisible : ESlateVisibility::Collapsed);
	if (Visible != ItemGrid->GetListItems())
	{
		const TGuardValue<bool> RefreshGuard(bRefreshingList, true);
		ItemGrid->SetListItems(Visible);
		int32 NewIndex = Visible.IndexOfByKey(Previous);
		if (NewIndex == INDEX_NONE && Previous)
		{
			NewIndex = Visible.IndexOfByPredicate([Previous](const UObject* Item)
			{
				return CastChecked<UItemListEntry>(Item)->GetKey() == Previous->GetKey();
			});
		}
		SelectIndex(NewIndex == INDEX_NONE ? PreviousIndex : NewIndex, true);
	}
	SetDetailItem(GetSelectedItem());
	if (ActiveCategory != PreviousCategory)
	{
		OnCategoryChanged.Broadcast(ActiveCategory, DisplayName);
	}
}

void URPGInventoryWidget::SelectIndex(int32 Index, bool bScroll)
{
	if (ItemGrid->GetNumItems() == 0)
	{
		ItemGrid->ClearSelection();
		return;
	}
	const int32 Target = FMath::Clamp(Index, 0, ItemGrid->GetNumItems() - 1);
	ItemGrid->SetSelectedIndex(Target);
	if (bScroll)
	{
		ItemGrid->ScrollIndexIntoView(Target);
	}
}

bool URPGInventoryWidget::Navigate(EUINavigation Direction)
{
	if (ItemGrid && GetFocusedNavigationTarget() == ItemGrid)
	{
		const FRPGRuntimeNavigationRegion* ItemsRegion = NavigationRegions.FindByPredicate(
			[](const FRPGRuntimeNavigationRegion& Region) { return Region.RegionId == ItemsRegionId; });
		const bool bCanWrap = ItemsRegion && ItemsRegion->bAllowWrap
			&& (!ItemsRegion->bRequireNewPressForWrap || !UIControlComponent || !UIControlComponent->bIsNavigating);
		if (ItemGrid->NavigateSelection(Direction, bCanWrap))
		{
			PlayUISoundEffect(NavigationSound);
			return true;
		}
	}
	return Super::Navigate(Direction);
}

bool URPGInventoryWidget::IsWidgetNavigatable(const UWidget* Widget) const
{
	if (!Widget || Widget == PreviousCategoryButton || Widget == NextCategoryButton)
	{
		return false;
	}
	const bool bIsItemAction = Widget == UseButton || Widget == CategoryActionButton;
	if (bItemActionsOpen != bIsItemAction)
	{
		return false;
	}
	if (Widget == ItemGrid)
	{
		return UWidget::ConvertSerializedVisibilityToRuntime(Widget->GetVisibility()).IsVisible();
	}
	return Super::IsWidgetNavigatable(Widget);
}

void URPGInventoryWidget::OnNavigationFocusChanged(UWidget* Current, UWidget* Previous)
{
	if (Previous && (Previous == UseButton || Previous == CategoryActionButton))
	{
		CastChecked<UButton>(Previous)->SetBackgroundColor(Previous == UseButton ? UseButtonBackground : CategoryActionButtonBackground);
	}
	if (Current && (Current == UseButton || Current == CategoryActionButton))
	{
		CastChecked<UButton>(Current)->SetBackgroundColor(FLinearColor(0.11f, 0.43f, 0.54f));
	}
}

void URPGInventoryWidget::SetItemActionsOpen(bool bOpen)
{
	if (bItemActionsOpen == bOpen)
	{
		return;
	}
	bItemActionsOpen = bOpen;
	RefreshItemActions(true);
	if (!bOpen)
	{
		SetNavigationFocusByWidget(ItemGrid);
	}
}

bool URPGInventoryWidget::HandlesPageSwitchInput() const
{
	return !bItemActionsOpen && Categories.Num() > 1 && (bShowAllItems || ActiveCategory.IsValid());
}

void URPGInventoryWidget::HandlePageSwitchInput(EUINavigation Direction)
{
	if (!HandlesPageSwitchInput() || (Direction != EUINavigation::Left && Direction != EUINavigation::Right))
	{
		return;
	}
	const int32 Index = FMath::Max(0, Categories.IndexOfByKey(ActiveCategory));
	const int32 Offset = Direction == EUINavigation::Left ? -1 : 1;
	RefreshListForCategory(Categories[(Index + Offset + Categories.Num()) % Categories.Num()]);
}

void URPGInventoryWidget::HandleUseClicked() { ExecuteItemAction(UseButton); }
void URPGInventoryWidget::HandleCategoryActionClicked() { ExecuteItemAction(CategoryActionButton); }
void URPGInventoryWidget::HandleCloseClicked() { Cancel(); }

void URPGInventoryWidget::HandleUseHovered()
{
	if (IsTop() && CanSelectItemAction(UseButton))
	{
		SetNavigationFocusByWidget(UseButton);
	}
}

void URPGInventoryWidget::HandleCategoryActionHovered()
{
	if (IsTop() && CanSelectItemAction(CategoryActionButton))
	{
		SetNavigationFocusByWidget(CategoryActionButton);
	}
}

void URPGInventoryWidget::HandleSelectionChanged(UObject* Item)
{
	if (!bRefreshingList)
	{
		SetItemActionsOpen(false);
		SetNavigationFocusByWidget(ItemGrid);
		SetUseFeedback(FText::GetEmpty());
		SetDetailItem(Cast<UItemListEntry>(Item));
	}
}

void URPGInventoryWidget::SetDetailItem(UItemListEntry* Item)
{
	if (DetailItem != Item)
	{
		if (DetailItem)
		{
			DetailItem->OnChanged.RemoveDynamic(this, &URPGInventoryWidget::RefreshDetails);
		}
		DetailItem = Item;
		if (DetailItem)
		{
			DetailItem->OnChanged.AddUniqueDynamic(this, &URPGInventoryWidget::RefreshDetails);
		}
		SetItemActionsOpen(false);
	}
	RefreshDetails();
}

void URPGInventoryWidget::RefreshDetails()
{
	TArray<FText> Labels;
	if (DetailItem)
	{
		for (FGameplayTag Tag : DetailItem->CategoryTags)
		{
			Labels.Add(GetCategoryDisplayName(Tag));
		}
	}
	DetailName->SetText(DetailItem ? DetailItem->DisplayName : FText::GetEmpty());
	DetailCategories->SetText(FText::Join(LOCTEXT("CategorySeparator", " · "), Labels));
	DetailDescription->SetText(DetailItem ? DetailItem->Description : FText::GetEmpty());
	DetailQuantity->SetText(DetailItem ? FText::Format(LOCTEXT("QuantityDetails", "Quantity: {0}   Available: {1}"),
		DetailItem->Quantity, DetailItem->AvailableQuantity) : FText::GetEmpty());
	RefreshItemActions();
}

const FInventoryCategoryAction* URPGInventoryWidget::GetCategoryAction() const
{
	const FInventoryCategoryAction* Action = ActiveCategory.IsValid() ? CategoryActions.Find(ActiveCategory) : nullptr;
	return Action && Action->ActionTag.IsValid() ? Action : nullptr;
}

const UItemAsset* URPGInventoryWidget::GetCategoryActionItem(const FInventoryCategoryAction* Action) const
{
	if (!Action || !Model || !DetailItem || DetailItem->AvailableQuantity <= 0)
	{
		return nullptr;
	}

	const UItemAsset* Definition = Model->FindDefinition(DetailItem->ItemId);
	const bool bInstance = DetailItem->InstanceId.IsValid();
	if (!Definition || Definition->IsInstanced() != bInstance || (bInstance && !Action->bAllowItemInstances))
	{
		return nullptr;
	}
	return (!Action->RequiredFragment || Definition->FindFragmentByClass(Action->RequiredFragment)) ? Definition : nullptr;
}

void URPGInventoryWidget::RefreshItemActions(bool bRebuild)
{
	const bool bHadUse = CanSelectItemAction(UseButton);
	const bool bHadCategoryAction = CanSelectItemAction(CategoryActionButton);
	const bool bShowActions = bItemActionsOpen && DetailItem;
	const auto UseAccess = UPlayerActionLibrary::GetPlayerActionAvailability(GetOwningPlayer(), RPGPlayerActions::UseInventoryItem);
	UseButton->SetVisibility(bShowActions ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
	UseButton->SetIsEnabled(bShowActions && DetailItem->bCanUse && UseAccess.bAllowed);
	UseButton->SetToolTipText(UseAccess.Reason);

	const FInventoryCategoryAction* Action = bShowActions ? GetCategoryAction() : nullptr;
	if (CategoryActionButton)
	{
		const bool bQCI = Action && Action->ActionTag.MatchesTagExact(FGameplayTag::RequestGameplayTag(TEXT("Inventory.Action.AssignQCI"), false));
		const auto Access = bQCI ? UPlayerActionLibrary::GetPlayerActionAvailability(GetOwningPlayer(), RPGPlayerActions::EditQuickCombatItems) :
			FPlayerActionAvailability{};
		CategoryActionButton->SetVisibility(Action ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
		CategoryActionButton->SetIsEnabled(Access.bAllowed && GetCategoryActionItem(Action) != nullptr);
		CategoryActionButton->SetToolTipText(Access.Reason);
		if (bQCI && !Access.bAllowed && UseAccess.bAllowed) { SetUseFeedback(Access.Reason); }
	}
	if (bShowActions && !UseAccess.bAllowed) { SetUseFeedback(UseAccess.Reason); }
	if (CategoryActionLabel)
	{
		CategoryActionLabel->SetText(Action ? Action->Label : FText::GetEmpty());
	}
	if (bRebuild || bHadUse != CanSelectItemAction(UseButton) || bHadCategoryAction != CanSelectItemAction(CategoryActionButton))
	{
		RebuildNavigation();
	}
	if (!GetFocusedNavigationTarget())
	{
		ResetNavigationFocus();
	}
}

void URPGInventoryWidget::RefreshActionAvailability()
{
	if (bItemActionsOpen) { SetUseFeedback(FText::GetEmpty()); }
	RefreshItemActions();
}

bool URPGInventoryWidget::CanSelectItemAction(const UButton* Button) const
{
	return bItemActionsOpen && (Button == UseButton || Button == CategoryActionButton) && IsWidgetNavigatable(Button);
}

bool URPGInventoryWidget::ExecuteItemAction(UButton* Button)
{
	if (!IsTop() || !CanSelectItemAction(Button) || GetSelectedItem() != DetailItem)
	{
		return false;
	}

	// Restore item navigation before the action can refresh the list or open a child page.
	SetItemActionsOpen(false);
	return Button == UseButton ? UseSelectedItem() : PerformCategoryAction();
}

bool URPGInventoryWidget::PerformCategoryAction()
{
	const FInventoryCategoryAction* Action = GetCategoryAction();
	const UItemAsset* Definition = GetCategoryActionItem(Action);
	if (!Definition)
	{
		return false;
	}
	if (Action->ActionTag.MatchesTagExact(FGameplayTag::RequestGameplayTag(TEXT("Inventory.Action.AssignQCI"), false)))
	{
		const auto Access = UPlayerActionLibrary::GetPlayerActionAvailability(GetOwningPlayer(), RPGPlayerActions::EditQuickCombatItems);
		if (!Access.bAllowed) { SetUseFeedback(Access.Reason); return false; }
	}

	const bool bStarted = RequestCategoryAction(Action->ActionTag, DetailItem, Definition);
	if (!bStarted)
	{
		SetUseFeedback(LOCTEXT("CategoryActionUnavailable", "This action is unavailable."));
	}
	return bStarted;
}

bool URPGInventoryWidget::Confirm_Implementation()
{
	if (!IsTop())
	{
		return false;
	}
	UWidget* Focused = GetFocusedNavigationTarget();
	if (bItemActionsOpen)
	{
		return ExecuteItemAction(Cast<UButton>(Focused));
	}
	if (Focused != ItemGrid)
	{
		return Super::Confirm_Implementation();
	}
	if (!DetailItem || GetSelectedItem() != DetailItem)
	{
		return false;
	}

	SetUseFeedback(FText::GetEmpty());
	SetItemActionsOpen(true);
	return true;
}

void URPGInventoryWidget::Cancel_Implementation()
{
	if (bItemActionsOpen && IsTop())
	{
		SetItemActionsOpen(false);
		return;
	}
	Super::Cancel_Implementation();
}

AActor* URPGInventoryWidget::ResolveUseTarget_Implementation(UItemListEntry* Item, AActor* User) const
{
	return Item && !Item->InteractionTag.IsValid() ? User : nullptr;
}

bool URPGInventoryWidget::UseSelectedItem(AActor* Target)
{
	UItemListEntry* Item = GetSelectedItem();
	if (!IsTop() || !Item || !Item->bCanUse)
	{
		return false;
	}
	const auto Access = UPlayerActionLibrary::GetPlayerActionAvailability(GetOwningPlayer(), RPGPlayerActions::UseInventoryItem);
	if (!Access.bAllowed) { SetUseFeedback(Access.Reason); return false; }
	AActor* User = GetOwningPlayerPawn();
	Target = IsValid(Target) ? Target : ResolveUseTarget(Item, User);
	if (!IsValid(User) || !IsValid(Target))
	{
		SetUseFeedback(LOCTEXT("TargetRequired", "This item requires a target."));
		return false;
	}

	FItemUseContext Context;
	Context.User = User;
	Context.Target = Target;
	return RequestUseItem(Item, Context);
}

void URPGInventoryWidget::SetUseFeedback(const FText& Message)
{
	StatusLabel->SetText(Message);
}

void URPGInventoryWidget::ShowUseResult(bool bSuccess, const FString& Diagnostic)
{
	SetUseFeedback(bSuccess ? LOCTEXT("UseSucceeded", "Item used.") : FText::FromString(Diagnostic));
}

#undef LOCTEXT_NAMESPACE
