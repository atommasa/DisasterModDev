// Copyright Ironic Studio. All Rights Reserved.
#include "Narrative/NarrativeQTEWidget.h"
#include "NarrativeSystemComponent.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Border.h"
#include "Components/VerticalBox.h"
#include "Components/TextBlock.h"
#include "Components/ProgressBar.h"
#include "GameFramework/PlayerController.h"

UNarrativeQTEWidget::UNarrativeQTEWidget(const FObjectInitializer& Initializer) : Super(Initializer)
{
	bCanCancel = false;
	bShowMouseCursor = false;
	SetIsFocusable(true);
}

void UNarrativeQTEWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	if (!WidgetTree || WidgetTree->RootWidget) { return; }
	auto* Border = WidgetTree->ConstructWidget<UBorder>();
	Border->SetPadding(FMargin(32));
	Border->SetBrushColor(FLinearColor(0.01f, 0.015f, 0.025f, 0.8f));
	Border->SetHorizontalAlignment(HAlign_Center);
	Border->SetVerticalAlignment(VAlign_Center);
	auto* Box = WidgetTree->ConstructWidget<UVerticalBox>();
	Prompt = WidgetTree->ConstructWidget<UTextBlock>();
	Prompt->SetJustification(ETextJustify::Center);
	Prompt->SetText(NSLOCTEXT("NarrativeQTE", "Preparing", "Ready..."));
	Box->AddChildToVerticalBox(Prompt);
	CompletionProgress = WidgetTree->ConstructWidget<UProgressBar>();
 CompletionProgress->SetFillColorAndOpacity(FLinearColor(0.12f, 0.7f, 0.4f));
 Box->AddChildToVerticalBox(CompletionProgress);
 Countdown = WidgetTree->ConstructWidget<UTextBlock>();
 Countdown->SetJustification(ETextJustify::Center);
 Box->AddChildToVerticalBox(Countdown);
 Progress = WidgetTree->ConstructWidget<UProgressBar>();
	Progress->SetPercent(1);
	Box->AddChildToVerticalBox(Progress);
	Border->SetContent(Box);
	WidgetTree->RootWidget = Border;
}

void UNarrativeQTEWidget::NativeTick(const FGeometry& Geometry, float DeltaTime)
{
	Super::NativeTick(Geometry, DeltaTime);
	const auto* PC = GetOwningPlayer();
	const auto* Playback = PC ? PC->FindComponentByClass<UNarrativeSystemComponent>() : nullptr;
	if (!Playback) { return; }
	const auto View = Playback->GetQTEView();
	if (!View.RequestID.IsValid()) { return; }
	if (Progress)
 {
  Progress->SetVisibility(View.bHasDeadline ? ESlateVisibility::Visible : ESlateVisibility::Collapsed);
  Progress->SetPercent(View.TimeLimit > 0 ? View.RemainingTime / View.TimeLimit : 0);
 }
	const auto& Input = View.InputProgress;
 if (CompletionProgress)
 {
  CompletionProgress->SetVisibility(Input.InputMode == ETaggedInputChallengeMode::Press ? ESlateVisibility::Collapsed : ESlateVisibility::Visible);
  CompletionProgress->SetPercent(Input.Progress);
 }
 if (Countdown)
 {
  Countdown->SetText(View.bHasDeadline ?
   FText::Format(NSLOCTEXT("NarrativeQTE", "Remaining", "Time remaining: {0}s"), FText::AsNumber(View.RemainingTime)) :
   FText::Format(NSLOCTEXT("NarrativeQTE", "Elapsed", "Elapsed time: {0}s"), FText::AsNumber(View.ElapsedTime)));
 }
 if (Prompt)
 {
		FString Keys;
		for (FKey Key : View.InputKeys) { if (!Keys.IsEmpty()) { Keys += TEXT(" / "); } Keys += Key.GetDisplayName().ToString(); }
		if (Keys.IsEmpty()) { Keys = View.RequiredInputTag.ToString(); }
		if (View.WindowMode == ENarrativeQTEWindowMode::SequenceMarks && !View.bWindowOpen && !View.bSuspended)
  { Prompt->SetText(NSLOCTEXT("NarrativeQTE", "WaitForWindow", "Get ready...")); return; }
  FText Instruction = FText::Format(NSLOCTEXT("NarrativeQTE", "Press", "Press {0}"), FText::FromString(Keys));
  if (Input.InputMode == ETaggedInputChallengeMode::Mash)
  {
   Instruction = FText::Format(NSLOCTEXT("NarrativeQTE", "MashProgress", "Press {0}: {1} / {2}{3}{4}"), FText::FromString(Keys),
    FText::AsPercent(Input.Progress), FText::AsPercent(Input.SuccessThreshold),
    Input.bOppositionEnabled ? NSLOCTEXT("NarrativeQTE", "Opposition", " - Opposition") : FText::GetEmpty(),
    Input.bSucceedOnThreshold ? FText::GetEmpty() : NSLOCTEXT("NarrativeQTE", "SettleAtEnd", " - Judged at end"));
  }
  else if (Input.InputMode == ETaggedInputChallengeMode::Hold)
  {
   Instruction = FText::Format(NSLOCTEXT("NarrativeQTE", "Hold", "Hold {0}: {1} / {2}s"), FText::FromString(Keys),
    FText::AsNumber(Input.HeldTime), FText::AsNumber(Input.RequiredHoldTime));
  }
  Prompt->SetText(View.bSuspended ? NSLOCTEXT("NarrativeQTE", "Suspended", "Paused") :
			Instruction);
	}
}
