// Copyright Ironic Studio. All Rights Reserved.
#include "NarrativeUIRequest.h"
#include "NarrativeSystemComponent.h"
#include "NarrativeRuntimeGraph.h"
#include "Nodes/NarrativeShowUINodeInfo.h"
#include "Components/UIControlComponent.h"
#include "Controllers/RPGPlayerController.h"
#include "RPGRootUILayout.h"
#include "Widgets/UIWidgetStack.h"
#include "UObject/StrongObjectPtr.h"

UWorld* UNarrativeUIRequest::GetWorld() const { return Component.IsValid() ? Component->GetWorld() : nullptr; }

bool UNarrativeUIRequest::Start(UNarrativeSystemComponent* Owner, const UNarrativeShowUINodeInfo* Info, FString& Diagnostic)
{
	Component = Owner;
	Node = Owner->CurrentNode;
	Generation = Owner->Generation;
	Layer = Info->Layer;
	if (!Info->ValidatePresentation(Diagnostic)) { return false; }
	auto* PC = Cast<ARPGPlayerController>(Owner->GetOwner());
	UI = PC ? PC->FindComponentByClass<UUIControlComponent>() : nullptr;
	if (!PC || !PC->IsLocalController() || !UI.IsValid())
	{ Diagnostic = TEXT("Show UI requires a local RPG PlayerController, UIControlComponent and concrete presentation widget."); return false; }
	bLive = true;
	bOwnsControl = true; // Publish ownership before the synchronous control-mode callbacks.
	if (!UI->RequestUIControl(this)) { Diagnostic = TEXT("Show UI could not acquire UI control."); return false; }
	if (!HasIdentity()) { return false; }
	if (!UI->InitializeRootLayout()) { Diagnostic = TEXT("Show UI requires a configured UI Root Layout."); return false; }
	if (!HasIdentity()) { return false; }
	Root = UI->GetRootLayout();
	if (!Root.IsValid() || !Root->IsInViewport() || !Root->GetStackForLayer(Layer))
	{ Diagnostic = TEXT("Show UI requires a visible Root Layout with the selected layer stack."); return false; }
	FRPGUIOpenArgs Args;
	Args.ContextObject = Info->ContextData;
	Args.ContextTag = Info->PresentationTag;
	TStrongObjectPtr<UNarrativePresentationWidget> Prepared(Cast<UNarrativePresentationWidget>(UI->PushWidget(Layer, Info->WidgetClass, Args)));
	if (!HasIdentity())
	{
		if (Prepared && UI.IsValid()) { Prepared->Detach(); UI->RemoveWidget(Layer, Prepared.Get()); }
		return false;
	}
	Page = Prepared.Get();
	if (!Page) { Diagnostic = TEXT("Show UI page could not be created."); return false; }
	if (!HasPage())
	{
		Owner->HandleUIResolved(this, ENarrativeUIResult::Cancelled, TEXT("Show UI page was removed during initialization."));
		return false;
	}
	Page->Request = this;
	Page->ContextData = Info->ContextData;
	Page->PresentationTag = Info->PresentationTag;
	Page->bAllowPresentationCancel = Info->bAllowCancel;
	Page->SetIsFocusable(true);
	if (IsForeground()) { Page->SetUserFocus(PC); }
	if (!HasIdentity()) { return false; }
	Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UNarrativeUIRequest::Tick));
	// All ownership and ticker state exist before Blueprint is allowed to complete synchronously.
	Page->Activate(IsForeground());
	return HasIdentity();
}

bool UNarrativeUIRequest::HasIdentity() const
{
	const auto* Owner = Component.Get();
	const auto* PC = Owner ? Cast<ARPGPlayerController>(Owner->GetOwner()) : nullptr;
	return bLive && Owner && Owner->ActiveUI == this && Owner->Generation == Generation && Owner->CurrentNode == Node.Get() &&
		Owner->State == ENarrativePlaybackState::WaitingForUI && PC && !PC->IsActorBeingDestroyed() && UI.IsValid() &&
		PC->GetControlMode() == ERPGControlMode::UI;
}

bool UNarrativeUIRequest::HasPage() const
{
	const auto* Stack = Root.IsValid() ? Root->GetStackForLayer(Layer) : nullptr;
	return UI.IsValid() && UI->GetRootLayout() == Root.Get() && Root.IsValid() && Root->IsInViewport() && Stack && Page &&
		Stack->ContainsWidget(Page) && Page->GetParent() == Stack;
}

bool UNarrativeUIRequest::IsForeground() const
{
	return HasIdentity() && HasPage() && Root->IsVisible() && Page->IsVisible() && UI->GetTopInteractiveWidget() == Page;
}

void UNarrativeUIRequest::Resolve(ENarrativeUIResult Result)
{
	if (!HasIdentity() || !HasPage() || bPending) { return; }
	bPending = true;
	PendingResult = Result;
}

bool UNarrativeUIRequest::Tick(float)
{
	TStrongObjectPtr<UNarrativeUIRequest> Self(this);
	TStrongObjectPtr<UNarrativeSystemComponent> Owner(Component.Get());
	if (!bLive || !Owner) { return false; }
	if (!HasIdentity() || !HasPage())
	{
		Owner->HandleUIResolved(this, ENarrativeUIResult::Cancelled, TEXT("The presentation page, UI control or owner was removed."));
		return false;
	}
	const bool bForeground = IsForeground();
	Page->Activate(bForeground);
	if (!HasIdentity()) { return false; }
	if (bPending && IsForeground())
	{
		Owner->HandleUIResolved(this, PendingResult, FString());
		return false;
	}
	return bLive;
}

void UNarrativeUIRequest::Stop()
{
	bLive = false;
	FTSTicker::GetCoreTicker().RemoveTicker(Ticker);
	Ticker.Reset();
	TStrongObjectPtr<UNarrativePresentationWidget> Removed(Page);
	Page = nullptr;
	if (Removed) { Removed->Detach(); }
	TStrongObjectPtr<UUIControlComponent> Control(UI.Get());
	if (Control)
	{
		if (Removed) { Control->RemoveWidget(Layer, Removed.Get()); }
		if (bOwnsControl && IsValid(Control.Get())) { Control->ReleaseUIControl(this); }
	}
	bOwnsControl = false;
}

void UNarrativeUIRequest::BeginDestroy() { Stop(); Super::BeginDestroy(); }
