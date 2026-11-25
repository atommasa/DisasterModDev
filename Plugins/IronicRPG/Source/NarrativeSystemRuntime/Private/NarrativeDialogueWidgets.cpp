// Copyright Ironic Studio. All Rights Reserved.
#include "NarrativeSystemComponent.h"
#include "Narrative/DialogueWidgetInterface.h"
#include "Components/UIControlComponent.h"
#include "Widgets/WidgetBase.h"
#include "Widgets/UIWidgetStack.h"
#include "RPGRootUILayout.h"
#include "GameFramework/PlayerController.h"
#include "UObject/StrongObjectPtr.h"

namespace DialogueWidgets
{
	void Remove(UUserWidget* Widget, UUIControlComponent* UI, UUIWidgetStack* Stack, ERPGUILayer Layer)
	{
		if (!IsValid(Widget)) { return; }
		if (auto* Page = Cast<UWidgetBase>(Widget))
		{
			if (IsValid(UI)) { UI->RemoveWidget(Layer, Page); }
			if (IsValid(Stack) && Stack->ContainsWidget(Page)) { Stack->RemoveWidget(Page); }
		}
		Widget->RemoveFromParent();
	}
}

UUserWidget* UNarrativeSystemComponent::EnsureDialogueWidget(FGameplayTag Tag)
{
	const uint64 Expected = Generation;
	UClass* Class = ResolveDialogueWidgetClass(Tag).Get();
	const bool bFocused = GetInteractionMode() == EDialogueInteractionMode::Focused;
	auto* PC = Cast<APlayerController>(GetOwner());
	auto* UI = PC ? PC->FindComponentByClass<UUIControlComponent>() : nullptr;
	const bool bAttached = IsValid(ManagedDialogueWidget) && (bManagedDialogueFocused ?
		ManagedDialogueStack.IsValid() && ManagedDialogueStack->ContainsWidget(Cast<UWidgetBase>(ManagedDialogueWidget)) :
		ManagedDialogueWidget->IsInViewport());
	if (IsValid(ManagedDialogueWidget) && ManagedDialogueWidget->GetClass() == Class && bFocused == bManagedDialogueFocused &&
		(!bFocused || ManagedDialogueLayer == DialogueWidgetLayer) && bAttached)
	{ DialogueWidgetDiagnostic.Reset(); return ManagedDialogueWidget; }

	// Invalidate work owned by the outgoing UI while preserving this line's reading time and Graph position.
	if (bHasPresentedLine && ManagedDialogueWidget)
	{ ++PresentationToken; bWaitText = bWaitVoice = false; ReadyAt = -1; }
	ReleaseDialogueWidget(ENarrativeEndReason::Cancelled, TEXT("Dialogue widget replaced."));
	if (Generation != Expected || !IsDialogueActive() || bFinishing || bEndingPlay) { return nullptr; }
	if (!Class) { DialogueWidgetDiagnostic = TEXT("No dialogue widget class is configured for the current mode."); return nullptr; }
	if (!Class->ImplementsInterface(UDialogueWidgetInterface::StaticClass()))
	{ DialogueWidgetDiagnostic = TEXT("Dialogue widget class must implement DialogueWidgetInterface."); return nullptr; }
	if (!PC || !PC->IsLocalController() || !PC->GetLocalPlayer())
	{ DialogueWidgetDiagnostic = TEXT("Dialogue widgets require a local PlayerController with a LocalPlayer."); return nullptr; }
	if (bFocused && !UI)
	{ DialogueWidgetDiagnostic = TEXT("Focused dialogue widgets require UIControlComponent."); return nullptr; }

	const ERPGUILayer Layer = DialogueWidgetLayer;
	TStrongObjectPtr<UUIControlComponent> Control(UI);
	TStrongObjectPtr<UUIWidgetStack> Stack;
	TStrongObjectPtr<UUserWidget> Prepared;
	if (bFocused)
	{
		if (!UI->InitializeRootLayout())
		{ DialogueWidgetDiagnostic = TEXT("Dialogue Root Layout could not be initialized."); return nullptr; }
		if (Generation != Expected || !IsDialogueActive() || !IsValid(UI->GetRootLayout())) { return nullptr; }
		Stack.Reset(UI->GetRootLayout()->GetStackForLayer(Layer));
		if (!Stack.IsValid()) { DialogueWidgetDiagnostic = TEXT("The dialogue UI layer has no stack."); return nullptr; }
		FRPGUIOpenArgs Args; Args.ContextObject = this; Args.ContextTag = Tag;
		Prepared.Reset(UI->PushWidget(Layer, Class, Args));
	}
	else
	{
		Prepared.Reset(CreateWidget<UUserWidget>(PC, Class));
		if (Prepared.IsValid() && Generation == Expected && IsDialogueActive() && !bFinishing && !bEndingPlay)
		{
			Prepared->SetIsFocusable(false);
			if (!Prepared->AddToPlayerScreen(FreeMovementDialogueZOrder)) { Prepared.Reset(); }
		}
	}
	if (!Prepared.IsValid())
	{ DialogueWidgetDiagnostic = TEXT("Dialogue widget could not be created or attached."); return nullptr; }
	if (Generation != Expected || !IsDialogueActive() || bFinishing || bEndingPlay)
	{
		IDialogueWidgetInterface::Execute_EndDialoguePresentation(Prepared.Get(), ENarrativeEndReason::Cancelled, TEXT("Playback ended during creation."));
		DialogueWidgets::Remove(Prepared.Get(), bFocused ? Control.Get() : nullptr, Stack.Get(), Layer);
		return nullptr;
	}

	ManagedDialogueWidget = Prepared.Get();
	ManagedDialogueUI = bFocused ? Control.Get() : nullptr;
	ManagedDialogueStack = Stack.Get();
	ManagedDialogueLayer = Layer;
	bManagedDialogueFocused = bFocused;
	DialogueWidgetDiagnostic.Reset();
	IDialogueWidgetInterface::Execute_InitializeDialogueWidget(Prepared.Get(), this);
	if (Generation != Expected || ManagedDialogueWidget != Prepared.Get() || !IsDialogueActive()) { return nullptr; }
	UpdateDialogueWidgetVisibility();
	return Prepared.Get();
}

void UNarrativeSystemComponent::ReleaseDialogueWidget(ENarrativeEndReason Reason, const FString& Diagnostic)
{
	TStrongObjectPtr<UNarrativeSystemComponent> Self(this);
	TStrongObjectPtr<UUserWidget> Widget(ManagedDialogueWidget);
	TStrongObjectPtr<UUIControlComponent> UI(ManagedDialogueUI.Get());
	TStrongObjectPtr<UUIWidgetStack> Stack(ManagedDialogueStack.Get());
	const auto Layer = ManagedDialogueLayer;
	ManagedDialogueWidget = nullptr; ManagedDialogueUI.Reset(); ManagedDialogueStack.Reset();
	if (!Widget.IsValid()) { return; }
	TGuardValue<bool> Updating(bUpdatingDialogueWidget, true);
	IDialogueWidgetInterface::Execute_EndDialoguePresentation(Widget.Get(), Reason, Diagnostic);
	DialogueWidgets::Remove(Widget.Get(), UI.Get(), Stack.Get(), Layer);
}

void UNarrativeSystemComponent::UpdateDialogueWidgetVisibility()
{
	if (!IsValid(ManagedDialogueWidget)) { return; }
	// The stack owns visibility while another page covers this one.
	if (bManagedDialogueFocused && ManagedDialogueWidget->GetVisibility() == ESlateVisibility::Hidden &&
		ManagedDialogueStack.IsValid() && ManagedDialogueStack->GetTopWidget() != ManagedDialogueWidget) { return; }
	ManagedDialogueWidget->SetVisibility(!bHasPresentedLine && !bWidgetOptionsPresented ? ESlateVisibility::Collapsed :
		bManagedDialogueFocused ? ESlateVisibility::Visible : ESlateVisibility::HitTestInvisible);
}

void UNarrativeSystemComponent::PublishLinePresentation(const FText& Speaker, const FDialogueLine& Line, FGameplayTag Tag)
{
	TStrongObjectPtr<UNarrativeSystemComponent> Self(this);
	const uint64 Expected = Generation;
	ManagedSpeakerName = Speaker; ManagedPresentationTag = Tag; bWidgetOptionsPresented = false;
	{
		TGuardValue<bool> Updating(bUpdatingDialogueWidget, true);
		TGuardValue<bool> Pumping(bPumping, true);
		TStrongObjectPtr<UUserWidget> Widget(EnsureDialogueWidget(Tag));
		if (Generation != Expected) { return; }
		if (Widget.IsValid())
		{
			IDialogueWidgetInterface::Execute_PresentDialogueLine(Widget.Get(), Speaker, Line, Tag);
			if (Generation != Expected) { return; }
			UpdateDialogueWidgetVisibility();
		}
	}
	if (Generation == Expected) { OnLinePresented.Broadcast(Speaker, Line, Tag); }
}

void UNarrativeSystemComponent::PublishOptionPresentation(const TArray<FNarrativeOptionView>& Options, FGameplayTag Tag)
{
	TStrongObjectPtr<UNarrativeSystemComponent> Self(this);
	const uint64 Expected = Generation;
	ManagedPresentationTag = Tag; bWidgetOptionsPresented = !Options.IsEmpty();
	{
		TGuardValue<bool> Updating(bUpdatingDialogueWidget, true);
		TGuardValue<bool> Pumping(bPumping, true);
		TStrongObjectPtr<UUserWidget> Widget(EnsureDialogueWidget(Tag));
		if (Generation != Expected) { return; }
		if (Widget.IsValid())
		{
			IDialogueWidgetInterface::Execute_PresentDialogueOptions(Widget.Get(), Options, Tag);
			if (Generation != Expected) { return; }
			UpdateDialogueWidgetVisibility();
		}
	}
	if (Generation == Expected) { OnOptionsPresented.Broadcast(Options, Tag); }
}

void UNarrativeSystemComponent::ClearDialogueWidgetLine()
{
	TStrongObjectPtr<UUserWidget> Widget(ManagedDialogueWidget);
	if (!Widget.IsValid()) { return; }
	TGuardValue<bool> Updating(bUpdatingDialogueWidget, true);
	IDialogueWidgetInterface::Execute_ClearDialogueLine(Widget.Get());
	UpdateDialogueWidgetVisibility();
}

void UNarrativeSystemComponent::ClearDialogueWidgetOptions()
{
	const bool bHadOptions = bWidgetOptionsPresented;
	bWidgetOptionsPresented = false;
	TStrongObjectPtr<UUserWidget> Widget(ManagedDialogueWidget);
	if (!Widget.IsValid() || !bHadOptions) { return; }
	TGuardValue<bool> Updating(bUpdatingDialogueWidget, true);
	IDialogueWidgetInterface::Execute_PresentDialogueOptions(Widget.Get(), {}, ManagedPresentationTag);
	UpdateDialogueWidgetVisibility();
}

void UNarrativeSystemComponent::RefreshDialogueWidget()
{
	if (bUpdatingDialogueWidget || !IsDialogueActive()) { return; }
	if (!bHasPresentedLine && !bWidgetOptionsPresented)
	{
		if (ManagedDialogueWidget && bManagedDialogueFocused != (GetInteractionMode() == EDialogueInteractionMode::Focused))
		{ ReleaseDialogueWidget(ENarrativeEndReason::Cancelled, TEXT("Dialogue interaction mode changed.")); }
		return;
	}
	const uint64 Expected = Generation;
	const FText Speaker = ManagedSpeakerName;
	const FDialogueLine Line = CurrentLine;
	const TArray<FNarrativeOptionView> Options = CurrentOptions;
	UUserWidget* Previous = ManagedDialogueWidget;
	TGuardValue<bool> Updating(bUpdatingDialogueWidget, true);
	TGuardValue<bool> Refreshing(bRefreshingDialogueWidget, true);
	TGuardValue<bool> Pumping(bPumping, true);
	TStrongObjectPtr<UUserWidget> Widget(EnsureDialogueWidget(ManagedPresentationTag));
	if (Generation != Expected || !Widget.IsValid() || Widget.Get() == Previous) { return; }
	if (bHasPresentedLine)
	{ IDialogueWidgetInterface::Execute_PresentDialogueLine(Widget.Get(), Speaker, Line, ManagedPresentationTag); }
	if (Generation != Expected || ManagedDialogueWidget != Widget.Get()) { return; }
	if (bWidgetOptionsPresented)
	{ IDialogueWidgetInterface::Execute_PresentDialogueOptions(Widget.Get(), Options, ManagedPresentationTag); }
	UpdateDialogueWidgetVisibility();
}
