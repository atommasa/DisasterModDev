// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "CharacterAbilityLoadout.h"
#include "DataTypes/RPGId.h"
#include "Items/EquipmentTypes.h"
#include "Widgets/Contents/InteractiveWidget.h"
#include "Widgets/MenuBase.h"
#include "RPGCharacterMenu.generated.h"

class UBorder;
class UBlueprintAsyncActionBase;
class UButton;
class UCharacterAsset;
class UCharacterSubsystem;
class UCombatAttributeSet;
class UCombatComponent;
class UImage;
class UItemListModel;
class ULevelAttributeSet;
class UProgressBar;
class UScrollBox;
class UTextBlock;
class UTexture2D;
class UVerticalBox;
struct FCharacterStatSnapshot;
struct FStreamableHandle;
template<typename TResult> class TRPGCoroutine;

UCLASS(Abstract)
class RPGGAMEPLAY_API URPGCharacterRosterRow : public UInteractiveWidget
{
	GENERATED_BODY()

public:
	FRPGId GetCharacterId() const { return CharacterId; }
	void SetCharacter(FRPGId Id, const FText& Name, const FText& Level, const FText& Status, bool bSelected);

protected:
	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UBorder> RowBackground;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> RowName;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> RowLevel;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> RowStatus;

private:
	FRPGId CharacterId;
};

UCLASS(Abstract)
class RPGGAMEPLAY_API URPGCharacterMenuWidget : public UMenuBase
{
	GENERATED_BODY()

public:
	URPGCharacterMenuWidget(const FObjectInitializer& ObjectInitializer);

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void OnNavigationFocusChanged(UWidget* Current, UWidget* Previous) override;

	UFUNCTION(BlueprintCallable, Category="Character Menu")
	void RefreshRoster();

	UFUNCTION(BlueprintCallable, Category="Character Menu")
	void StopRoster();

	UFUNCTION()
	void OpenCharacter(UInteractiveWidget* Widget);

protected:
	UPROPERTY(EditDefaultsOnly, Category="Character Menu")
	TSubclassOf<URPGCharacterRosterRow> RowClass;

	UPROPERTY(EditDefaultsOnly, Category="Character Menu")
	TSubclassOf<UWidgetBase> DetailClass;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UScrollBox> RosterScroll;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UVerticalBox> RosterRows;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> EmptyRoster;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UBorder> CharacterPreview;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> PreviewName;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> PreviewLevel;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> PreviewStatus;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UButton> BackButton;

private:
	void LoadDefinitions();
	void RestoreSelection();
	void UpdateRosterText();

private:
	UPROPERTY(Transient)
	TMap<FRPGId, TObjectPtr<UCharacterAsset>> Definitions;

	TWeakObjectPtr<UCharacterSubsystem> Characters;
	TArray<FRPGId> OrderedIds;
	FRPGId SelectedId;
	uint64 LoadRevision = 0;
	bool bPresenting = false;
	bool bRebuildingRows = false;
};

UCLASS(Abstract)
class RPGGAMEPLAY_API URPGCharacterEquipmentRow : public UInteractiveWidget
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintPure, Category="Equipment")
	FGameplayTag GetEquipmentSlot() const { return EquipmentSlot; }

	UFUNCTION(BlueprintPure, Category="Equipment")
	FRPGId GetItemId() const { return ItemId; }

	// The copy index distinguishes counted rows when restoring focus.
	TPair<FRPGId, int32> GetChoiceKey() const { return {ItemId, CopyIndex}; }
	void Present(FGameplayTag InSlot, FRPGId InItem, const FText& Title, const FText& Detail, UTexture2D* Icon, bool bSelectable, int32 InCopyIndex);
	void ShowOwner(const FText& Name, UTexture2D* Portrait);
	void SetFocused(bool bFocused);

protected:
	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UBorder> RowBackground;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> RowTitle;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> RowDetail;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UImage> RowItemIcon;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UWidget> OwnerBadge;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UImage> OwnerPortrait;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> OwnerInitial;

private:
	FGameplayTag EquipmentSlot;
	FRPGId ItemId;
	int32 CopyIndex = INDEX_NONE;
};

UCLASS(Abstract)
class RPGGAMEPLAY_API URPGCharacterSkillRow : public UInteractiveWidget
{
	GENERATED_BODY()

public:
	UFUNCTION(BlueprintPure, Category="Skills")
	FGameplayTag GetSkillSlot() const { return SkillSlot; }

	UFUNCTION(BlueprintPure, Category="Skills")
	FRPGId GetAbilityId() const { return AbilityId; }

	void Present(FGameplayTag SlotTag, FRPGId Id, const FText& Title, const FText& Detail);
	void SetIcon(UTexture2D* Icon);
	void SetFocused(bool bFocused);

protected:
	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UBorder> RowBackground;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UImage> RowIcon;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> RowTitle;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> RowDetail;

private:
	FGameplayTag SkillSlot;
	FRPGId AbilityId;
};

UCLASS(Abstract)
class RPGGAMEPLAY_API URPGCharacterDetailWidget : public UMenuBase
{
	GENERATED_BODY()

public:
	URPGCharacterDetailWidget(const FObjectInitializer& ObjectInitializer);
	virtual void HandlePageSwitchInput(EUINavigation Direction) override;
	virtual void Cancel_Implementation() override;

	UFUNCTION(BlueprintPure, Category="Character Menu")
	FRPGId GetCharacterId() const { return FRPGId(GetOpenArgs().ContextName); }

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual bool IsWidgetNavigatable(const UWidget* Widget) const override;
	virtual void OnNavigationFocusChanged(UWidget* Current, UWidget* Previous) override;

	UFUNCTION(BlueprintCallable, Category="Character Menu")
	void RefreshCharacter();

	UFUNCTION(BlueprintCallable, Category="Character Menu")
	void StopCharacter();

	UFUNCTION(BlueprintCallable, Category="Character Menu")
	void RefreshEquipment();

	UFUNCTION(BlueprintImplementableEvent, Category="Character Menu")
	void OnEquipmentRefreshRequested();

	UFUNCTION(BlueprintCallable, Category="Character Menu")
	void SetEquipment(const FEquipmentSaveData& Equipment);

	UFUNCTION(BlueprintImplementableEvent, Category="Equipment")
	void OnEquipmentChoicesRequested();

	UFUNCTION(BlueprintCallable, Category="Equipment")
	void SetEquipmentChoices(const TMap<FRPGId, FEquipmentInventoryEntry>& Snapshot, bool bReady);

	UFUNCTION(BlueprintImplementableEvent, Category="Equipment")
	void OnEquipRequested(FGameplayTag SlotTag, FRPGId ItemId);

	UFUNCTION(BlueprintImplementableEvent, Category="Equipment")
	void OnUnequipRequested(FGameplayTag SlotTag);

	UFUNCTION(BlueprintImplementableEvent, Category="Equipment")
	void OnCancelEquipRequest(UBlueprintAsyncActionBase* Request);

	UFUNCTION(BlueprintCallable, Category="Equipment")
	void TrackEquipRequest(UBlueprintAsyncActionBase* Request);

	UFUNCTION(BlueprintCallable, Category="Equipment")
	void FinishEquipmentChange(bool bSuccess, const FString& Diagnostic);

protected:
	UPROPERTY(EditDefaultsOnly, Category="Equipment")
	TSubclassOf<URPGCharacterEquipmentRow> EquipmentRowClass;

	UPROPERTY(EditDefaultsOnly, Category="Skills")
	TSubclassOf<URPGCharacterSkillRow> SkillRowClass;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> CharacterName;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> CharacterStatus;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> StatSource;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> LevelValue;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> ExperienceValue;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UProgressBar> ExperienceBar;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> HealthValue;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> SpiritValue;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> AttackValue;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> DefenseValue;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> CombatStateValue;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UVerticalBox> EquipmentRows;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UScrollBox> EquipmentPage;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UVerticalBox> EquipmentChoices;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> EquipmentPickerTitle;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> EquipmentStatus;

	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UScrollBox> SkillsPage;

	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UVerticalBox> SkillSlots;

	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UVerticalBox> SkillChoices;

	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UTextBlock> SkillListHeading;

	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UTextBlock> SkillStatus;

	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UTextBlock> SkillDescription;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UButton> StatsTab;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UButton> EquipmentTab;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UButton> SkillsTab;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UButton> BackButton;

private:
	UFUNCTION()
	void ShowStats();

	UFUNCTION()
	void ShowEquipment();

	UFUNCTION()
	void ShowSkills();

	UFUNCTION()
	void OnStatChanged(float Value);

	UFUNCTION()
	void SelectEquipmentRow(UInteractiveWidget* Widget);

	UFUNCTION()
	void SelectSkillRow(UInteractiveWidget* Widget);
	UFUNCTION()
	void RefreshActionAvailability();

	void UpdateStats();
	void WatchStats(const FCharacterStatSnapshot& Stats);
	void UpdateTabs();
	void LoadDefinition();
	void StopEquipmentPresentation();
	bool CanChangeEquipment() const;
	void CloseEquipmentPicker();
	void CancelEquipmentChange();
	void RefreshEquipmentItems();
	void LoadEquipmentOwners();
	void RebuildEquipmentRows();
	void RebuildEquipmentChoices();
	void RestoreEquipmentFocus();
	URPGCharacterEquipmentRow* AddEquipmentRow(UVerticalBox& Panel, FGameplayTag SlotTag, FRPGId ItemId,
		const FText& Title, const FText& Detail, UTexture2D* Icon, bool bSelectable, int32 CopyIndex = INDEX_NONE);

	void UpdateSkillTab(bool bActive);
	void StopSkillPresentation();
	void CloseSkillPicker();
	void RefreshSkills();
	void LoadSkillIcons(FRPGId CharacterId, uint64 Revision);
	void RebuildSkillRows();
	void RefreshSkillStatus();
	void RestoreSkillFocus();
	void UpdateSkillFocus(UWidget* Current, UWidget* Previous);
	void FinishSkillChange(EAbilitySlotResult Result, bool bRemoving);
	URPGCharacterSkillRow* AddSkillRow(UVerticalBox& Panel, FGameplayTag SlotTag, FRPGId Id, const FText& Title, const FText& Detail);
	static TRPGCoroutine<void> ReadSkills(TWeakObjectPtr<URPGCharacterDetailWidget> Widget,
		TWeakObjectPtr<UCharacterSubsystem> Source, FRPGId CharacterId, uint64 Revision);
	static TRPGCoroutine<void> AssignSkill(TWeakObjectPtr<URPGCharacterDetailWidget> Widget,
		TWeakObjectPtr<UCharacterSubsystem> Source, FRPGId CharacterId, FGameplayTag SlotTag, FRPGId AbilityId, uint64 Revision);

private:
	UPROPERTY(Transient)
	TObjectPtr<UCharacterAsset> Definition;

	UPROPERTY(Transient)
	TMap<FRPGId, TObjectPtr<UCharacterAsset>> EquipmentOwners;

	UPROPERTY(Transient)
	TObjectPtr<UItemListModel> EquipmentItems;

	UPROPERTY(Transient)
	TObjectPtr<UBlueprintAsyncActionBase> PendingEquipRequest;

	TWeakObjectPtr<UCharacterSubsystem> Characters;
	TWeakObjectPtr<ULevelAttributeSet> LevelSet;
	TWeakObjectPtr<UCombatAttributeSet> CombatSet;
	TWeakObjectPtr<UCombatComponent> Combat;
	FDelegateHandle CombatChangedHandle;
	FEquipmentSaveData DisplayedEquipment;
	TMap<FRPGId, FEquipmentInventoryEntry> EquipmentInventory;
	TSet<FRPGId> RequestedEquipmentOwners;
	TArray<TSharedPtr<FStreamableHandle>> EquipmentPortraitLoads;
	FGameplayTag FocusedEquipmentSlot;
	FGameplayTag EditingSlot;
	TOptional<TPair<FRPGId, int32>> FocusedEquipmentChoice;
	FText EquipmentFeedback;
	uint64 DefinitionRevision = 0;
	bool bPresenting = false;
	bool bHasEquipment = false;
	bool bDefinitionLoading = false;
	bool bEquipmentTabActive = false;
	bool bHasEquipmentChoices = false;
	bool bEquipmentInventoryReady = false;
	bool bEquipmentChangePending = false;
	bool bRemovingEquipment = false;

	FCharacterAbilityLoadout SkillLoadout;
	TSharedPtr<FStreamableHandle> SkillIconLoad;
	FGameplayTag FocusedSkillSlot;
	FGameplayTag EditingSkillSlot;
	TOptional<FRPGId> FocusedSkillChoice;
	FText SkillFeedback;
	uint64 SkillReadRevision = 0;
	uint64 SkillChangeRevision = 0;
	bool bSkillTabActive = false;
	bool bSkillLoading = false;
	bool bSkillChangePending = false;
};
