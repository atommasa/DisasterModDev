// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "Input/PlayerKeyBindingSubsystem.h"
#include "Widgets/Contents/ButtonBase.h"
#include "Widgets/MenuBase.h"
#include "RPGKeyBindingMenu.generated.h"

class UBorder;
class UScrollBox;
class UTextBlock;
class UVerticalBox;

/** Displays one editable mapping from the local player's binding catalog. */
UCLASS(Abstract, Blueprintable)
class RPGGAMEPLAY_API URPGKeyBindingRow : public UButtonBase
{
	GENERATED_BODY()

public:
	void Present(const FPlayerKeyBinding& Binding);
	FName GetMappingName() const { return MappingName; }
	FKey GetCurrentKey() const { return CurrentKey; }

	virtual void PlayHover() override;
	virtual void PlayUnhover() override;

protected:
	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UBorder> RowBackground;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> BindingLabel;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> KeyLabel;

	UPROPERTY(EditDefaultsOnly, Category="Key Bindings")
	FLinearColor PanelColor = FLinearColor(0.045f, 0.052f, 0.060f);

	UPROPERTY(EditDefaultsOnly, Category="Key Bindings")
	FLinearColor FocusedColor = FLinearColor(0.17f, 0.135f, 0.076f);

private:
	FName MappingName;
	FKey CurrentKey;
};

/** Presents Blueprint-authored controls and captures a single replacement key on the foreground page. */
UCLASS(Abstract, Blueprintable)
class RPGGAMEPLAY_API URPGKeyBindingMenuWidget : public UMenuBase
{
	GENERATED_BODY()

public:
	explicit URPGKeyBindingMenuWidget(const FObjectInitializer& ObjectInitializer);

	virtual bool Navigate(EUINavigation Direction) override;
	virtual bool Confirm_Implementation() override;
	virtual void Cancel_Implementation() override;

protected:
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;
	virtual void NativeTick(const FGeometry& MyGeometry, float InDeltaTime) override;
	virtual void NativeOnFocusLost(const FFocusEvent& InFocusEvent) override;
	virtual FReply NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;
	virtual FReply NativeOnKeyUp(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent) override;
	virtual FReply NativeOnPreviewMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual FReply NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent) override;
	virtual void NativeOnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent) override;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UVerticalBox> BindingRows;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UScrollBox> BindingScroll;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UPanelWidget> BrowseActions;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UPanelWidget> ConflictActions;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UTextBlock> StatusText;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UInteractiveWidget> BackButton;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UInteractiveWidget> CancelChangeButton;

	UPROPERTY(meta=(BindWidget))
	TObjectPtr<UInteractiveWidget> SwapButton;

	UPROPERTY(EditDefaultsOnly, Category="Key Bindings")
	TSubclassOf<URPGKeyBindingRow> RowClass;

private:
	enum class EState { Browsing, Capturing, Conflict };

	UFUNCTION()
	void RefreshBindings();

	UFUNCTION()
	void BeginCapture(UInteractiveWidget* Widget);

	UFUNCTION()
	void GoBack(UInteractiveWidget* Widget);

	UFUNCTION()
	void CancelChange(UInteractiveWidget* Widget);

	UFUNCTION()
	void SwapBindings(UInteractiveWidget* Widget);

	void FinishCapture(FKey Key);
	void SetState(EState NewState);
	void SetStatus(const FText& Message);
	void RestoreSelectedRow();
	void ShowResult(const FPlayerKeyBindingResult& Result);

private:
	UPROPERTY(Transient)
	TObjectPtr<UPlayerKeyBindingSubsystem> BindingSubsystem;

	EState State = EState::Browsing;
	bool bSwapRequested = false;
	FName SelectedMapping;
	FName ConflictingMapping;
	FKey PreviousKey;
	FKey CandidateKey;
};
