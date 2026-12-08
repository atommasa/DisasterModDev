// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/IUserObjectListEntry.h"
#include "Components/TileView.h"
#include "Containers/Ticker.h"
#include "Items/ItemFragment.h"
#include "UI/ItemListModel.h"
#include "Widgets/MenuBase.h"
#include "RPGInventoryWidget.generated.h"

class UBorder;
class UButton;
class UImage;
class UTextBlock;

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FInventoryCategoryChanged, FGameplayTag, CategoryTag, const FText&, DisplayName);

USTRUCT(BlueprintType)
struct RPGGAMEPLAY_API FInventoryCategoryAction
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category="Action", meta=(Categories="Inventory.Action"))
	FGameplayTag ActionTag;

	UPROPERTY(EditAnywhere, Category="Action")
	FText Label;

	UPROPERTY(EditAnywhere, Category="Action")
	TSubclassOf<UItemFragment> RequiredFragment;

	UPROPERTY(EditAnywhere, Category="Action")
	bool bAllowItemInstances = false;
};

UCLASS()
class RPGGAMEPLAY_API URPGInventoryTileView : public UTileView
{
	GENERATED_BODY()

public:
	URPGInventoryTileView(const FObjectInitializer& ObjectInitializer);
	int32 GetColumnCount() const;
	bool NavigateSelection(EUINavigation Direction, bool bCanWrap = false);

protected:
	virtual TSharedRef<STableViewBase> RebuildListWidget() override;
};

UCLASS(Abstract, Blueprintable)
class RPGGAMEPLAY_API URPGItemTileWidget : public UUserWidget, public IUserObjectListEntry
{
	GENERATED_BODY()

protected:
	virtual void NativeOnListItemObjectSet(UObject* ListItemObject) override;
	virtual void NativeOnEntryReleased() override;
	virtual void NativeOnItemSelectionChanged(bool bIsSelected) override;

protected:
	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UBorder> TileBackground;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UImage> ItemIcon;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> ItemName;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> ItemQuantity;

private:
	UFUNCTION()
	void RefreshEntry();
	void ApplySelection(bool bSelected);

private:
	UPROPERTY(Transient)
	TObjectPtr<UItemListEntry> Entry;
};

UCLASS(Abstract, Blueprintable)
class RPGGAMEPLAY_API URPGInventoryWidget : public UMenuBase
{
	GENERATED_BODY()

public:
	URPGInventoryWidget(const FObjectInitializer& ObjectInitializer);
	virtual bool Navigate(EUINavigation Direction) override;
	virtual bool Confirm_Implementation() override;
	virtual void Cancel_Implementation() override;
	virtual bool HandlesPageSwitchInput() const override;
	virtual void HandlePageSwitchInput(EUINavigation Direction) override;

	UFUNCTION(BlueprintPure, Category="Inventory|Category")
	FGameplayTag GetActiveCategory() const { return ActiveCategory; }

	UFUNCTION(BlueprintPure, Category="Inventory|Category")
	FText GetCategoryDisplayName(FGameplayTag CategoryTag) const;

	UFUNCTION(BlueprintCallable, Category="Inventory")
	bool UseSelectedItem(AActor* Target = nullptr);

	UFUNCTION(BlueprintPure, Category="Inventory")
	UItemListEntry* GetSelectedItem() const;

	UFUNCTION(BlueprintCallable, Category="Inventory")
	void SetInventorySnapshot(const TMap<FRPGId, int32>& Owned, const TMap<FRPGId, int32>& Available, const TArray<FItemInstanceData>& Instances);

public:
	/** Broadcast after the selected category and item list have changed. An empty tag means All items or no active page. */
	UPROPERTY(BlueprintAssignable, Category="Inventory|Category")
	FInventoryCategoryChanged OnCategoryChanged;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual bool IsWidgetNavigatable(const UWidget* Widget) const override;
	virtual void OnNavigationFocusChanged(UWidget* Current, UWidget* Previous) override;

	UFUNCTION(BlueprintNativeEvent, Category="Inventory")
	AActor* ResolveUseTarget(UItemListEntry* Item, AActor* User) const;
	virtual AActor* ResolveUseTarget_Implementation(UItemListEntry* Item, AActor* User) const;

	UFUNCTION(BlueprintImplementableEvent, Category="Inventory")
	void OnInventoryOpened();

	UFUNCTION(BlueprintImplementableEvent, Category="Inventory")
	void OnInventoryClosed();

	UFUNCTION(BlueprintImplementableEvent, Category="Inventory")
	void OnInventoryRefreshRequested();

	UFUNCTION(BlueprintCallable, Category="Inventory")
	void QueueInventoryRefresh();

	UFUNCTION(BlueprintCallable, Category="Inventory")
	void StopInventoryPresentation();

	UFUNCTION(BlueprintImplementableEvent, Category="Inventory")
	bool RequestUseItem(UItemListEntry* Item, const FItemUseContext& Context);

	UFUNCTION(BlueprintImplementableEvent, Category="Inventory|Category")
	bool RequestCategoryAction(FGameplayTag ActionTag, UItemListEntry* Item, const UItemAsset* Definition);

	UFUNCTION(BlueprintCallable, Category="Inventory")
	void ShowUseResult(bool bSuccess, const FString& Diagnostic);

protected:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Inventory|Category", meta=(Categories="Item.Category"))
	TMap<FGameplayTag, FText> CategoryDisplayNames;

	/** Primary item action for each exact category tag. */
	UPROPERTY(EditDefaultsOnly, Category="Inventory|Category", meta=(Categories="Item.Category"))
	TMap<FGameplayTag, FInventoryCategoryAction> CategoryActions;

	/** Includes categories listed in Category Display Names even when no inventory item matches them. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Inventory|Category")
	bool bShowEmptyCategories = false;

	/** Includes the All items page. When disabled, the first visible entry in Category Display Names is the default. */
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Inventory|Category")
	bool bShowAllItems = true;

	UPROPERTY(BlueprintReadOnly, meta=(BindWidget))
	TObjectPtr<URPGInventoryTileView> ItemGrid;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> CategoryLabel;

	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UButton> PreviousCategoryButton;

	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UButton> NextCategoryButton;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> EmptyLabel;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> DetailName;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> DetailCategories;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> DetailQuantity;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> DetailDescription;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> StatusLabel;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UButton> UseButton;

	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UButton> CategoryActionButton;

	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UTextBlock> CategoryActionLabel;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UButton> CloseButton;

private:
	void RefreshList();
	void RefreshListForCategory(FGameplayTag RequestedCategory);
	FGameplayTag ResolveCategory(FGameplayTag RequestedCategory, const TSet<FGameplayTag>& AvailableCategories) const;
	void SetUseFeedback(const FText& Message);
	void SelectIndex(int32 Index, bool bScroll);
	void SetItemActionsOpen(bool bOpen);
	void RefreshItemActions(bool bRebuild = false);
	UFUNCTION()
	void RefreshActionAvailability();
	bool CanSelectItemAction(const UButton* Button) const;
	bool ExecuteItemAction(UButton* Button);
	const FInventoryCategoryAction* GetCategoryAction() const;
	const UItemAsset* GetCategoryActionItem(const FInventoryCategoryAction* Action) const;
	bool PerformCategoryAction();

	UFUNCTION()
	void HandleUseClicked();

	UFUNCTION()
	void HandleCategoryActionClicked();

	UFUNCTION()
	void HandleUseHovered();

	UFUNCTION()
	void HandleCategoryActionHovered();

	UFUNCTION()
	void HandleCloseClicked();

	void HandleSelectionChanged(UObject* Item);
	void SetDetailItem(UItemListEntry* Item);

	UFUNCTION()
	void RefreshDetails();

private:
	UPROPERTY(Transient)
	TObjectPtr<UItemListModel> Model;

	UPROPERTY(Transient)
	TObjectPtr<UItemListEntry> DetailItem;

	TArray<FGameplayTag> Categories;
	FGameplayTag ActiveCategory;
	FTSTicker::FDelegateHandle RefreshHandle;
	FLinearColor UseButtonBackground;
	FLinearColor CategoryActionButtonBackground;
	bool bItemActionsOpen = false;
	bool bRefreshingList = false;
};
