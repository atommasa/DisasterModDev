// Copyright Ironic Studio. All Rights Reserved.

#include "UI/RPGGameOverMenu.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/Button.h"
#include "Components/Overlay.h"
#include "Components/OverlaySlot.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "RPGGameMode.h"

#define LOCTEXT_NAMESPACE "GameOverMenu"

namespace
{
	const FLinearColor GameOverButtonColor(0.58f, 0.63f, 0.73f);
	const FLinearColor GameOverFocusColor(1.f, 0.81f, 0.52f);

	UButton* AddGameOverButton(UWidgetTree& Tree, UVerticalBox& Actions, FName Name, const FText& Label)
	{
		UButton* Button = Tree.ConstructWidget<UButton>(UButton::StaticClass(), Name);
		Button->SetBackgroundColor(GameOverButtonColor);

		UTextBlock* Text = Tree.ConstructWidget<UTextBlock>();
		Text->SetText(Label);
		Text->SetJustification(ETextJustify::Center);
		Text->SetColorAndOpacity(FSlateColor(FLinearColor(0.035f, 0.044f, 0.062f)));
		FSlateFontInfo Font = Text->GetFont();
		Font.Size = 16;
		Text->SetFont(Font);

		USizeBox* ButtonContent = Tree.ConstructWidget<USizeBox>();
		ButtonContent->SetMinDesiredHeight(44.f);
		ButtonContent->SetContent(Text);
		Button->SetContent(ButtonContent);
		Actions.AddChildToVerticalBox(Button)->SetPadding(FMargin(0.f, 0.f, 0.f, 8.f));
		return Button;
	}
}

URPGGameOverMenu::URPGGameOverMenu(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
	bShowMouseCursor = true;
	bCanCancel = false;
	StaticNavigationRegions.Add({TEXT("GameOverActions"), FWidgetChild(nullptr, TEXT("GameOverActions")), ERPGNavigationRegionLayout::VerticalList});
}

TSharedRef<SWidget> URPGGameOverMenu::RebuildWidget()
{
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		auto* Overlay = WidgetTree->ConstructWidget<UOverlay>();
		WidgetTree->RootWidget = Overlay;
		auto* Backdrop = WidgetTree->ConstructWidget<UBorder>();
		Backdrop->SetBrushColor(FLinearColor(0.012f, 0.016f, 0.025f, 0.8f));
		UOverlaySlot* BackdropSlot = Overlay->AddChildToOverlay(Backdrop);
		BackdropSlot->SetHorizontalAlignment(HAlign_Fill);
		BackdropSlot->SetVerticalAlignment(VAlign_Fill);

		auto* Frame = WidgetTree->ConstructWidget<USizeBox>();
		Frame->SetWidthOverride(420.f);
		UOverlaySlot* FrameSlot = Overlay->AddChildToOverlay(Frame);
		FrameSlot->SetHorizontalAlignment(HAlign_Center);
		FrameSlot->SetVerticalAlignment(VAlign_Center);

		auto* Panel = WidgetTree->ConstructWidget<UBorder>();
		Panel->SetBrushColor(FLinearColor(0.032f, 0.04f, 0.058f, 0.97f));
		Panel->SetPadding(FMargin(28.f, 30.f));
		Frame->SetContent(Panel);
		auto* Body = WidgetTree->ConstructWidget<UVerticalBox>();
		Panel->SetContent(Body);

		auto* Title = WidgetTree->ConstructWidget<UTextBlock>();
		Title->SetText(LOCTEXT("Title", "Game Over"));
		Title->SetJustification(ETextJustify::Center);
		Title->SetColorAndOpacity(FSlateColor(FLinearColor(0.94f, 0.91f, 0.88f)));
		FSlateFontInfo TitleFont = Title->GetFont();
		TitleFont.Size = 36;
		Title->SetFont(TitleFont);
		Body->AddChildToVerticalBox(Title)->SetPadding(FMargin(0.f, 0.f, 0.f, 24.f));

		auto* Actions = WidgetTree->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("GameOverActions"));
		Body->AddChildToVerticalBox(Actions);
		ContinueButton = AddGameOverButton(*WidgetTree, *Actions, TEXT("ContinueButton"), LOCTEXT("Continue", "Continue from latest save"));
		TitleButton = AddGameOverButton(*WidgetTree, *Actions, TEXT("TitleButton"), LOCTEXT("ReturnToTitle", "Return to title screen"));
		StatusText = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("StatusText"));
		StatusText->SetAutoWrapText(true);
		StatusText->SetJustification(ETextJustify::Center);
		StatusText->SetColorAndOpacity(FSlateColor(FLinearColor(0.76f, 0.8f, 0.88f)));
		StatusText->SetVisibility(ESlateVisibility::Collapsed);
		Body->AddChildToVerticalBox(StatusText)->SetPadding(FMargin(0.f, 8.f, 0.f, 0.f));
	}
	return Super::RebuildWidget();
}

void URPGGameOverMenu::NativeConstruct()
{
	Super::NativeConstruct();
	if (ContinueButton) { ContinueButton->OnClicked.AddUniqueDynamic(this, &URPGGameOverMenu::Continue); }
	if (TitleButton) { TitleButton->OnClicked.AddUniqueDynamic(this, &URPGGameOverMenu::ReturnToTitle); }
}

void URPGGameOverMenu::SetActions(bool bCanContinue, bool bCanReturnToTitle, const FText& Feedback)
{
	if (ContinueButton) { ContinueButton->SetIsEnabled(bCanContinue); }
	if (TitleButton) { TitleButton->SetIsEnabled(bCanReturnToTitle); }
	if (StatusText)
	{
		StatusText->SetText(Feedback);
		StatusText->SetVisibility(Feedback.IsEmpty() ? ESlateVisibility::Collapsed : ESlateVisibility::HitTestInvisible);
	}

	RebuildNavigation();
	UWidget* Focus = GetFocusedNavigationTarget();
	if (!Focus || !Focus->GetIsEnabled()) { SetNavigationFocusByWidget(bCanContinue ? ContinueButton.Get() : TitleButton.Get()); }
}

void URPGGameOverMenu::OnNavigationFocusChanged(UWidget* Current, UWidget* Previous)
{
	Super::OnNavigationFocusChanged(Current, Previous);
	if (auto* Button = Cast<UButton>(Previous)) { Button->SetBackgroundColor(GameOverButtonColor); }
	if (auto* Button = Cast<UButton>(Current)) { Button->SetBackgroundColor(GameOverFocusColor); }
}

void URPGGameOverMenu::Continue()
{
	if (ARPGGameMode* Mode = ARPGGameMode::GetRPGGameMode(this)) { Mode->ContinueFromGameOver(); }
}

void URPGGameOverMenu::ReturnToTitle()
{
	if (ARPGGameMode* Mode = ARPGGameMode::GetRPGGameMode(this)) { Mode->ReturnToTitleFromGameOver(); }
}

#undef LOCTEXT_NAMESPACE
