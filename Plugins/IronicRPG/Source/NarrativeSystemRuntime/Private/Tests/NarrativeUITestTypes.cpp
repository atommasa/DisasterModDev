// Copyright Ironic Studio. All Rights Reserved.
#include "Tests/NarrativeUITestTypes.h"
#include "Animation/WidgetAnimation.h"
#include "Blueprint/WidgetTree.h"
#include "Components/Image.h"
#include "MovieScene.h"
#include "NarrativeSystemComponent.h"
#include "UObject/StrongObjectPtr.h"

void UNarrativeUITestWidget::NativeOnInitialized()
{
	TStrongObjectPtr<UNarrativeUITestWidget> Self(this);
	Super::NativeOnInitialized();
	WidgetTree->RootWidget = WidgetTree->ConstructWidget<UImage>();
	Animation = NewObject<UWidgetAnimation>(this);
	Animation->MovieScene = NewObject<UMovieScene>(Animation);
	Animation->MovieScene->SetTickResolutionDirectly(FFrameRate(30, 1));
	Animation->MovieScene->SetDisplayRate(FFrameRate(30, 1));
	Animation->MovieScene->SetPlaybackRange(0, 300);
	if (const auto& Callback = GetDefault<UNarrativeUITestWidget>()->OnInit) { Callback(this); }
}

void UNarrativeUITestWidget::OnPresentationStarted_Implementation()
{
	++Starts;
	if (const auto& Callback = GetDefault<UNarrativeUITestWidget>()->OnStart) { Callback(this); }
}

void UNarrativeUITestWidget::OnPresentationConfirmed_Implementation()
{
	++Confirms;
	if (const auto& Callback = GetDefault<UNarrativeUITestWidget>()->OnConfirm) { Callback(this); }
	else { Super::OnPresentationConfirmed_Implementation(); }
}

TSharedPtr<const FWidgetAnimationState> UNarrativeUITestWidget::GetTestAnimationState() const { return GetAnimationState(Animation); }

void UNarrativeManagedDialogueTestWidget::NativeOnInitialized()
{
	TStrongObjectPtr<UNarrativeManagedDialogueTestWidget> Self(this);
	Super::NativeOnInitialized();
	WidgetTree->RootWidget = WidgetTree->ConstructWidget<UImage>();
	auto* Defaults = GetMutableDefault<UNarrativeManagedDialogueTestWidget>();
	Defaults->LastCreated = this;
	if (Defaults->OnBirth) { Defaults->OnBirth(this); }
}

void UNarrativeManagedDialogueTestWidget::InitializeDialogueWidget_Implementation(UNarrativeSystemComponent* InComponent)
{
	Component = InComponent; ++Initializations;
	if (const auto& Hook = GetDefault<UNarrativeManagedDialogueTestWidget>()->OnInitialize) { Hook(this); }
}

void UNarrativeManagedDialogueTestWidget::PresentDialogueLine_Implementation(const FText& Name, const FDialogueLine& Line, FGameplayTag Tag)
{
	Speaker = Name; CurrentLine = Line; Options.Reset(); ++Lines;
	Token = Component->GetLinePresentationToken(); bWasRefresh = Component->IsRefreshingDialogueWidget();
	if (const auto& Hook = GetDefault<UNarrativeManagedDialogueTestWidget>()->OnLine) { Hook(this); }
}

void UNarrativeManagedDialogueTestWidget::PresentDialogueOptions_Implementation(const TArray<FNarrativeOptionView>& InOptions, FGameplayTag Tag)
{ Options = InOptions; }

void UNarrativeManagedDialogueTestWidget::ClearDialogueLine_Implementation()
{ CurrentLine = FDialogueLine(); ++Clears; }

void UNarrativeManagedDialogueTestWidget::EndDialoguePresentation_Implementation(ENarrativeEndReason Reason, const FString& Diagnostic)
{
	++Ends; LastReason = Reason; CurrentLine = FDialogueLine(); Options.Reset();
	if (const auto& Hook = GetDefault<UNarrativeManagedDialogueTestWidget>()->OnEnd) { Hook(this); }
}

void UNarrativePassiveDialogueTestWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	WidgetTree->RootWidget = WidgetTree->ConstructWidget<UImage>();
}
