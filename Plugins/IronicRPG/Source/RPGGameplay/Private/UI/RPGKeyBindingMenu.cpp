// Copyright Ironic Studio. All Rights Reserved.

#include "UI/RPGKeyBindingMenu.h"

#include "Components/Border.h"
#include "Components/ScrollBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Engine/LocalPlayer.h"
#include "GameFramework/PlayerController.h"
#include "Input/Events.h"

#define LOCTEXT_NAMESPACE "RPGKeyBindingMenu"

void URPGKeyBindingRow::Present(const FPlayerKeyBinding& Binding)
{
	MappingName = Binding.MappingName;
	CurrentKey = Binding.CurrentKey;
	BindingLabel->SetText(Binding.DisplayName);
	KeyLabel->SetText(CurrentKey.GetDisplayName());
}

void URPGKeyBindingRow::PlayHover()
{
	Super::PlayHover();
	RowBackground->SetBrushColor(FocusedColor);
}

void URPGKeyBindingRow::PlayUnhover()
{
	Super::PlayUnhover();
	RowBackground->SetBrushColor(PanelColor);
}

URPGKeyBindingMenuWidget::URPGKeyBindingMenuWidget(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SetIsFocusable(true);
	bShowMouseCursor = true;
	bAllowSwitchingInput = false;
}

void URPGKeyBindingMenuWidget::NativeConstruct()
{
	Super::NativeConstruct();
	BackButton->OnWidgetClicked.AddUniqueDynamic(this, &URPGKeyBindingMenuWidget::GoBack);
	CancelChangeButton->OnWidgetClicked.AddUniqueDynamic(this, &URPGKeyBindingMenuWidget::CancelChange);
	SwapButton->OnWidgetClicked.AddUniqueDynamic(this, &URPGKeyBindingMenuWidget::SwapBindings);

	BindingSubsystem = ULocalPlayer::GetSubsystem<UPlayerKeyBindingSubsystem>(GetOwningLocalPlayer());
	if (BindingSubsystem) { BindingSubsystem->OnKeyBindingsChanged.AddUniqueDynamic(this, &URPGKeyBindingMenuWidget::RefreshBindings); }
	SetState(EState::Browsing);
	RefreshBindings();
}

void URPGKeyBindingMenuWidget::NativeDestruct()
{
	if (BindingSubsystem) { BindingSubsystem->OnKeyBindingsChanged.RemoveDynamic(this, &URPGKeyBindingMenuWidget::RefreshBindings); }
	BindingSubsystem = nullptr;
	State = EState::Browsing;
	bSwapRequested = false;
	CandidateKey = EKeys::Invalid;
	ClearDynamicNavigationRegions();
	Super::NativeDestruct();
}

void URPGKeyBindingMenuWidget::NativeTick(const FGeometry& MyGeometry, float InDeltaTime)
{
	Super::NativeTick(MyGeometry, InDeltaTime);
	const APlayerController* Controller = GetOwningPlayer();
	if (!bSwapRequested || !BindingSubsystem || !Controller || !IsTop()) { return; }
	// A UI confirm key can also be one of the two keys being swapped.
	if (Controller->IsInputKeyDown(PreviousKey) || Controller->IsInputKeyDown(CandidateKey)) { return; }

	const FName OtherMapping = ConflictingMapping;
	const FKey OtherKey = CandidateKey;
	CancelChange(nullptr);
	ShowResult(BindingSubsystem->TrySwapKeyBindings(SelectedMapping, PreviousKey, OtherMapping, OtherKey));
}

void URPGKeyBindingMenuWidget::RefreshBindings()
{
	BindingRows->ClearChildren();
	if (!BindingSubsystem || !BindingSubsystem->AreKeyBindingsReady())
	{
		SetStatus(LOCTEXT("BindingsUnavailable", "Key bindings are unavailable."));
	}
	else
	{
		for (const FPlayerKeyBinding& Binding : BindingSubsystem->GetKeyBindings())
		{
			if (!Binding.bCanRebind || !RowClass) { continue; }
			URPGKeyBindingRow* Row = CreateWidget<URPGKeyBindingRow>(this, RowClass);
			if (!Row) { continue; }
			Row->Present(Binding);
			Row->OnWidgetClicked.AddUniqueDynamic(this, &URPGKeyBindingMenuWidget::BeginCapture);
			BindingRows->AddChildToVerticalBox(Row)->SetPadding(FMargin(0.f, 0.f, 0.f, 5.f));
		}
		SetStatus(BindingRows->GetChildrenCount() == 0 ? LOCTEXT("NoBindings", "There are no editable key bindings.") : FText::GetEmpty());
	}
	RebuildNavigation();
	if (State == EState::Browsing) { RestoreSelectedRow(); }
}

void URPGKeyBindingMenuWidget::SetState(EState NewState)
{
	State = NewState;
	const bool bConflict = State == EState::Conflict;
	BrowseActions->SetIsEnabled(State == EState::Browsing);
	ConflictActions->SetVisibility(bConflict ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);

	ClearDynamicNavigationRegions();
	if (bConflict)
	{
		RegisterNavigationRegion(TEXT("ConflictActions"), ConflictActions, ERPGNavigationRegionLayout::HorizontalList);
	}
	else
	{
		RegisterNavigationRegion(TEXT("KeyBindings"), BrowseActions, ERPGNavigationRegionLayout::VerticalList);
	}
	RebuildNavigation();
	if (bConflict) { SetNavigationFocusByWidget(CancelChangeButton); }
	else if (State == EState::Browsing) { RestoreSelectedRow(); }
}

void URPGKeyBindingMenuWidget::SetStatus(const FText& Message)
{
	StatusText->SetText(Message);
	StatusText->SetVisibility(Message.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
}

void URPGKeyBindingMenuWidget::RestoreSelectedRow()
{
	for (UWidget* Widget : BindingRows->GetAllChildren())
	{
		const URPGKeyBindingRow* Row = Cast<URPGKeyBindingRow>(Widget);
		if (Row && Row->GetMappingName() == SelectedMapping)
		{
			SetNavigationFocusByWidget(Widget);
			BindingScroll->ScrollWidgetIntoView(Widget, false);
			return;
		}
	}
	UWidget* First = BindingRows->GetChildAt(0);
	SetNavigationFocusByWidget(First ? First : BackButton.Get());
}

bool URPGKeyBindingMenuWidget::Navigate(EUINavigation Direction)
{
	if (State == EState::Capturing) { return false; }
	const bool bMoved = Super::Navigate(Direction);
	if (bMoved && Cast<URPGKeyBindingRow>(GetFocusedNavigationTarget()))
	{
		BindingScroll->ScrollWidgetIntoView(GetFocusedNavigationTarget());
	}
	return bMoved;
}

bool URPGKeyBindingMenuWidget::Confirm_Implementation()
{
	return State != EState::Capturing && Super::Confirm_Implementation();
}

void URPGKeyBindingMenuWidget::Cancel_Implementation()
{
	if (State == EState::Browsing) { Super::Cancel_Implementation(); }
	else { CancelChange(nullptr); }
}

void URPGKeyBindingMenuWidget::BeginCapture(UInteractiveWidget* Widget)
{
	const URPGKeyBindingRow* Row = Cast<URPGKeyBindingRow>(Widget);
	if (!Row || !BindingSubsystem || !IsTop() || State != EState::Browsing) { return; }

	SelectedMapping = Row->GetMappingName();
	PreviousKey = Row->GetCurrentKey();
	CandidateKey = EKeys::Invalid;
	SetState(EState::Capturing);
	SetStatus(LOCTEXT("WaitingForKey", "Press a key. Esc cancels."));
	SetUserFocus(GetOwningPlayer());
}

void URPGKeyBindingMenuWidget::GoBack(UInteractiveWidget*)
{
	Cancel();
}

void URPGKeyBindingMenuWidget::CancelChange(UInteractiveWidget*)
{
	if (State == EState::Browsing) { return; }
	CandidateKey = EKeys::Invalid;
	ConflictingMapping = NAME_None;
	bSwapRequested = false;
	SetState(EState::Browsing);
	SetStatus(FText::GetEmpty());
}

void URPGKeyBindingMenuWidget::SwapBindings(UInteractiveWidget*)
{
	if (State != EState::Conflict || !IsTop() || !SwapButton->GetIsEnabled()) { return; }
	bSwapRequested = true;
	SetStatus(LOCTEXT("ReleaseForSwap", "Release both keys to swap."));
}

void URPGKeyBindingMenuWidget::FinishCapture(FKey Key)
{
	if (CandidateKey != Key || !BindingSubsystem) { return; }
	SetState(EState::Browsing);
	const FPlayerKeyBindingResult Result = BindingSubsystem->TryRebindKey(SelectedMapping, Key);
	if (Result.Status != EPlayerKeyBindingStatus::Conflict)
	{
		ShowResult(Result);
		return;
	}

	ConflictingMapping = Result.ConflictingMappingName;
	SwapButton->SetIsEnabled(Result.bCanSwap);
	SetState(EState::Conflict);
	const FText Format = Result.bCanSwap
		? LOCTEXT("CanSwap", "{0} is already assigned to {1}. Swap the two keys?")
		: LOCTEXT("CannotSwap", "{0} is already assigned to {1}. This binding cannot be swapped.");
	SetStatus(FText::Format(Format, Key.GetDisplayName(), Result.ConflictingDisplayName));
}

void URPGKeyBindingMenuWidget::ShowResult(const FPlayerKeyBindingResult& Result)
{
	switch (Result.Status)
	{
	case EPlayerKeyBindingStatus::Success:
		SetStatus(FText::GetEmpty());
		break;
	case EPlayerKeyBindingStatus::ReservedKey:
		SetStatus(LOCTEXT("ReservedKey", "This key is reserved. Choose another key."));
		break;
	case EPlayerKeyBindingStatus::InvalidKey:
		SetStatus(LOCTEXT("InvalidKey", "Choose a keyboard key or a mouse button."));
		break;
	case EPlayerKeyBindingStatus::SaveFailed:
		SetStatus(LOCTEXT("SaveFailed", "The new binding could not be saved. Try again."));
		break;
	case EPlayerKeyBindingStatus::KeyStillPressed:
		SetStatus(LOCTEXT("KeyHeld", "Release both keys and try again."));
		break;
	default:
		RefreshBindings();
		SetStatus(LOCTEXT("BindingsChanged", "The binding changed. Select it again."));
		break;
	}
}

void URPGKeyBindingMenuWidget::NativeOnFocusLost(const FFocusEvent& InFocusEvent)
{
	Super::NativeOnFocusLost(InFocusEvent);
	if (State == EState::Capturing) { CancelChange(nullptr); }
}

FReply URPGKeyBindingMenuWidget::NativeOnPreviewKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	if (State == EState::Browsing || !IsTop()) { return Super::NativeOnPreviewKeyDown(InGeometry, InKeyEvent); }
	if (InKeyEvent.GetKey() == EKeys::Escape)
	{
		CancelChange(nullptr);
		return FReply::Handled();
	}
	if (State != EState::Capturing) { return Super::NativeOnPreviewKeyDown(InGeometry, InKeyEvent); }
	if (!CandidateKey.IsValid() && !InKeyEvent.IsRepeat()) { CandidateKey = InKeyEvent.GetKey(); }
	return FReply::Handled();
}

FReply URPGKeyBindingMenuWidget::NativeOnKeyUp(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	if (State != EState::Capturing || !IsTop() || InKeyEvent.GetKey() != CandidateKey) { return Super::NativeOnKeyUp(InGeometry, InKeyEvent); }
	FinishCapture(InKeyEvent.GetKey());
	return FReply::Handled();
}

FReply URPGKeyBindingMenuWidget::NativeOnPreviewMouseButtonDown(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (State != EState::Capturing || !IsTop()) { return Super::NativeOnPreviewMouseButtonDown(InGeometry, InMouseEvent); }
	if (!CandidateKey.IsValid()) { CandidateKey = InMouseEvent.GetEffectingButton(); }
	return FReply::Handled().CaptureMouse(TakeWidget());
}

FReply URPGKeyBindingMenuWidget::NativeOnMouseButtonUp(const FGeometry& InGeometry, const FPointerEvent& InMouseEvent)
{
	if (State != EState::Capturing || !IsTop()) { return Super::NativeOnMouseButtonUp(InGeometry, InMouseEvent); }
	FinishCapture(InMouseEvent.GetEffectingButton());
	return FReply::Handled().ReleaseMouseCapture();
}

void URPGKeyBindingMenuWidget::NativeOnMouseCaptureLost(const FCaptureLostEvent& CaptureLostEvent)
{
	Super::NativeOnMouseCaptureLost(CaptureLostEvent);
	if (State == EState::Capturing && CandidateKey.IsMouseButton()) { CancelChange(nullptr); }
}

#undef LOCTEXT_NAMESPACE
