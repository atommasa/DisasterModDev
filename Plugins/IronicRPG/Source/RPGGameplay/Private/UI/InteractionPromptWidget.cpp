// Copyright Ironic Studio. All Rights Reserved.

#include "UI/InteractionPromptWidget.h"

#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/SizeBox.h"
#include "Components/TextBlock.h"

void UInteractionPromptWidget::SetPromptView(const FInteractionFocusView& InPromptView)
{
	PromptView = InPromptView;
	if (GetCachedWidget().IsValid())
	{
		RefreshPrompt();
	}
}

void UInteractionPromptWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	if (!WidgetTree || WidgetTree->RootWidget)
	{
		return;
	}

	UBorder* Background = WidgetTree->ConstructWidget<UBorder>();
	Background->SetPadding(FMargin(12.0f, 8.0f));
	Background->SetBrushColor(FLinearColor(0.01f, 0.015f, 0.025f, 0.85f));
	UHorizontalBox* Row = WidgetTree->ConstructWidget<UHorizontalBox>();
	Background->SetContent(Row);

	USizeBox* IconSpace = WidgetTree->ConstructWidget<USizeBox>();
	IconSpace->SetWidthOverride(24.0f);
	IconSpace->SetHeightOverride(24.0f);
	InputIcon = WidgetTree->ConstructWidget<UImage>(UImage::StaticClass(), TEXT("InputIcon"));
	InputIcon->SetVisibility(ESlateVisibility::Hidden);
	IconSpace->SetContent(InputIcon);
	UHorizontalBoxSlot* IconSlot = Row->AddChildToHorizontalBox(IconSpace);
	IconSlot->SetVerticalAlignment(VAlign_Center);
	IconSlot->SetPadding(FMargin(0.0f, 0.0f, 10.0f, 0.0f));

	PromptLabel = WidgetTree->ConstructWidget<UTextBlock>(UTextBlock::StaticClass(), TEXT("PromptLabel"));
	FSlateFontInfo Font = PromptLabel->GetFont();
	Font.Size = 18.0f;
	PromptLabel->SetFont(Font);
	PromptLabel->SetWrapTextAt(360.0f);
	Row->AddChildToHorizontalBox(PromptLabel)->SetVerticalAlignment(VAlign_Center);
	WidgetTree->RootWidget = Background;
}

void UInteractionPromptWidget::NativeConstruct()
{
	Super::NativeConstruct();
	RefreshPrompt();
}

void UInteractionPromptWidget::RefreshPrompt()
{
	if (PromptLabel)
	{
		FText Label = PromptView.PromptText;
		if (Label.IsEmptyOrWhitespace())
		{
			Label = NSLOCTEXT("InteractionPrompt", "DefaultLabel", "Interact");
		}
		if (!PromptView.bEnabled && !PromptView.UnavailableReasonText.IsEmptyOrWhitespace())
		{
			Label = FText::Format(NSLOCTEXT("InteractionPrompt", "UnavailableLabel", "{0} ({1})"), Label, PromptView.UnavailableReasonText);
		}
		PromptLabel->SetText(Label);
	}
	OnPromptViewChanged();
}
