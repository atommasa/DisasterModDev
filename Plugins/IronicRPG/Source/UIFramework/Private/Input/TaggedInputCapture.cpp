// Copyright Ironic Studio. All Rights Reserved.

#include "Input/TaggedInputCapture.h"
#include "Components/UIControlComponent.h"
#include "Widgets/WidgetBase.h"
#include "Widgets/UIWidgetStack.h"
#include "RPGRootUILayout.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "EnhancedInputComponent.h"
#include "EnhancedInputSubsystems.h"
#include "Engine/LocalPlayer.h"
#include "Engine/GameViewportClient.h"
#include "Widgets/SViewport.h"
#include "Engine/World.h"
#include "Framework/Application/IInputProcessor.h"
#include "Framework/Application/SlateApplication.h"
#include "Framework/Application/SlateUser.h"
#include "Layout/WidgetPath.h"
#include "UObject/StrongObjectPtr.h"

bool FTaggedInputCaptureSettings::Validate(FString& Diagnostic) const
{
	if (!MappingContext || Bindings.IsEmpty()) { Diagnostic = TEXT("Tagged capture requires a mapping context and bindings."); return false; }
	TSet<FGameplayTag> Tags;
	TSet<const UInputAction*> Actions;
	for (const auto& Binding : Bindings)
	{
		const auto* Action = Binding.Action.Get();
		if (!Binding.InputTag.IsValid() || Tags.Contains(Binding.InputTag) || !Action || Actions.Contains(Action) ||
			Action->ValueType != EInputActionValueType::Boolean || !Action->Triggers.IsEmpty() || !Action->Modifiers.IsEmpty())
		{
			Diagnostic = TEXT("Capture bindings need unique tags and dedicated Boolean actions without modifiers or triggers.");
			return false;
		}
		Tags.Add(Binding.InputTag);
		Actions.Add(Action);
		bool bMapped = false;
		for (const auto& Mapping : MappingContext->GetMappings())
		{
			if (Mapping.Action != Action) { continue; }
			if (!Mapping.Triggers.IsEmpty() || !Mapping.Modifiers.IsEmpty() || !Mapping.Key.IsDigital() || Mapping.Key.IsVirtual())
			{
				Diagnostic = TEXT("Digital capture mappings must use valid keys without modifiers or triggers."); return false;
			}
			bMapped = true;
		}
		if (!bMapped) { Diagnostic = TEXT("A capture action has no key in its mapping context."); return false; }
	}
	return true;
}

// Passive held-edge observation survives request replacement; consumption is limited to the owning player's focused page.
class FTaggedUIInputProcessor : public IInputProcessor
{
public:
	explicit FTaggedUIInputProcessor(UUIControlComponent* InUI) : UI(InUI) {}
	virtual void Tick(float, FSlateApplication& App, TSharedRef<ICursor>) override
	{
		auto* Control = UI.Get();
		auto* PC = Control ? Cast<APlayerController>(Control->GetOwner()) : nullptr;
		auto* Player = PC ? PC->GetLocalPlayer() : nullptr;
		const auto User = Player ? Player->GetSlateUser() : nullptr;
		if (!Control || !User) { return; }
		bool bViewportFocused = false;
		Control->UpdateTaggedInputCaptureFocus(OwnsPageFocus(App, User->GetUserIndex(), bViewportFocused));
	}
	virtual bool HandleKeyDownEvent(FSlateApplication& App, const FKeyEvent& Event) override
	{ return Route(App, Event.GetUserIndex(), Event.GetKey(), true, Event.IsRepeat()); }
	virtual bool HandleKeyUpEvent(FSlateApplication& App, const FKeyEvent& Event) override
	{ return Route(App, Event.GetUserIndex(), Event.GetKey(), false, false); }
	virtual bool HandleMouseButtonDownEvent(FSlateApplication& App, const FPointerEvent& Event) override
	{ return Route(App, Event.GetUserIndex(), Event.GetEffectingButton(), true, false); }
	virtual bool HandleMouseButtonUpEvent(FSlateApplication& App, const FPointerEvent& Event) override
	{ return Route(App, Event.GetUserIndex(), Event.GetEffectingButton(), false, false); }

private:
	bool Route(FSlateApplication& App, uint32 UserIndex, FKey Key, bool bPressed, bool bRepeat)
	{
		auto* Control = UI.Get();
		auto* PC = Control ? Cast<APlayerController>(Control->GetOwner()) : nullptr;
		auto* Player = PC ? PC->GetLocalPlayer() : nullptr;
		const auto User = Player ? Player->GetSlateUser() : nullptr;
		if (!Control || !User || User->GetUserIndex() != UserIndex) { return false; }
		bool bViewportFocused = false;
		const bool bFocused = OwnsPageFocus(App, UserIndex, bViewportFocused);
		Control->UpdateTaggedInputCaptureFocus(bFocused);
		return Control->RouteTaggedCaptureKey(bFocused ? Control->TaggedCapturePage.Get() : nullptr,
			Key, bPressed, bRepeat, bFocused || bViewportFocused);
	}

	bool OwnsPageFocus(FSlateApplication& App, uint32 UserIndex, bool& bViewportFocused) const
	{
		auto* Control = UI.Get();
		auto* PC = Control ? Cast<APlayerController>(Control->GetOwner()) : nullptr;
		auto* Player = PC ? PC->GetLocalPlayer() : nullptr;
		auto* Page = Control ? Control->TaggedCapturePage.Get() : nullptr;
		const auto Focus = App.GetUserFocusedWidget(UserIndex);
		const auto PageWidget = Page ? Page->GetCachedWidget() : nullptr;
		if (!App.IsActive() || !Focus) { return false; }
		FWidgetPath Path;
		App.GeneratePathToWidgetUnchecked(Focus.ToSharedRef(), Path);
		const auto Viewport = Player && Player->ViewportClient ? Player->ViewportClient->GetGameViewportWidget() : nullptr;
		bViewportFocused = Viewport && Path.ContainsWidget(Viewport.Get());
		return PageWidget && Path.ContainsWidget(PageWidget.Get());
	}

private:
	TWeakObjectPtr<UUIControlComponent> UI;
};

FGuid UUIControlComponent::AcquireTaggedInputCapture(UObject* Source, UWidgetBase* Page, const FTaggedInputCaptureSettings& Settings,
	FOnCapturedInputTag Callback, FString& Diagnostic)
{
	if (!Callback.IsBound()) { Diagnostic = TEXT("A bound capture callback is required."); return {}; }
	return AcquireTaggedInputCapture(Source, Page, Settings, FOnCapturedInputEvent::CreateLambda(
		[Callback](const FTaggedInputEvent& Event)
		{ if (Event.Phase == ETaggedInputPhase::Pressed) { Callback.ExecuteIfBound(Event.InputTag); } }), Diagnostic);
}

FGuid UUIControlComponent::AcquireTaggedInputCapture(UObject* Source, UWidgetBase* Page, const FTaggedInputCaptureSettings& Settings,
	FOnCapturedInputEvent Callback, FString& Diagnostic)
{
	if (ExclusiveMenuRequestId.IsValid())
	{
		Diagnostic = TEXT("Input is reserved by an exclusive menu.");
		return {};
	}
	if (TaggedCaptureHandle.IsValid() && !IsTaggedInputCaptureValid(TaggedCaptureHandle))
	{ ReleaseTaggedInputCapture(TaggedCaptureHandle); }
	if (bEndingUIControl || bReleasingTaggedCapture || TaggedCaptureHandle.IsValid() || !IsValid(Source) || !IsValid(Page) || !Callback.IsBound())
	{ Diagnostic = TEXT("A valid source/page/callback and a free input capture slot are required."); return {}; }
	if (!Settings.Validate(Diagnostic)) { return {}; }
	if (!FSlateApplication::IsInitialized()) { Diagnostic = TEXT("Tagged capture requires Slate input routing."); return {}; }
	auto* PC = GetOwningPlayerController();
	auto* Local = PC ? PC->GetLocalPlayer() : nullptr;
	auto* Subsystem = Local ? Local->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>() : nullptr;
	bool bOwnedPage = false;
	for (ERPGUILayer Layer : { ERPGUILayer::Menu, ERPGUILayer::Modal, ERPGUILayer::System })
	{
		if (const auto* Stack = GetStackForLayer(Layer); Stack && Stack->ContainsWidget(Page)) { bOwnedPage = true; }
	}
	if (!PC || !PC->IsLocalController() || !Subsystem || Page->GetOwningPlayer() != PC || !bOwnedPage)
	{ Diagnostic = TEXT("Tagged capture requires the owning local player's stacked UI page."); return {}; }
	if (Subsystem->HasMappingContext(Settings.MappingContext))
	{ Diagnostic = TEXT("Capture mapping context must be dedicated and inactive before acquisition."); return {}; }
	if (const auto* Input = Cast<UEnhancedInputComponent>(PC->InputComponent))
	{
		for (const auto& Binding : Settings.Bindings)
		{
			for (const auto& Existing : Input->GetActionEventBindings())
			{
				if (Existing->GetAction() == Binding.Action)
				{ Diagnostic = TEXT("Capture actions must not already be bound to gameplay or UI commands."); return {}; }
			}
		}
	}
	bTaggedCaptureFocused = true;
	TaggedCaptureOwner = Source;
	TaggedCapturePage = Page;
	TaggedCaptureSettings = Settings;
	TaggedCaptureCallback = MoveTemp(Callback);
	TaggedCaptureHandle = FGuid::NewGuid();
	const FGuid Handle = TaggedCaptureHandle;
	FModifyContextOptions Options;
	Options.bForceImmediately = true;
	Options.bIgnoreAllPressedKeysUntilRelease = true;
	Subsystem->AddMappingContext(Settings.MappingContext, 10000, Options);
	if (TaggedCaptureHandle != Handle) { return {}; }
	for (const auto& Binding : Settings.Bindings)
	{
		const auto Keys = Subsystem->QueryKeysMappedToAction(Binding.Action);
		if (Keys.IsEmpty()) { Diagnostic = TEXT("A capture action has no effective input keys."); ReleaseTaggedInputCapture(Handle); return {}; }
		for (FKey Key : Keys)
		{
			if (TaggedCaptureKeys.Contains(Key))
			{ Diagnostic = TEXT("One physical key cannot map to multiple capture tags."); ReleaseTaggedInputCapture(Handle); return {}; }
			TaggedCaptureKeys.Add(Key, Binding.InputTag);
			if (PC->IsInputKeyDown(Key)) { TaggedDownKeys.Add(Key); }
		}
	}
	if (!TaggedInputProcessor && FSlateApplication::IsInitialized())
	{
		TaggedInputProcessor = MakeShared<FTaggedUIInputProcessor>(this);
		// Observe releases before the mouse blocker, including presses cancelled by a page change.
		FInputPreprocessorRegistrationKey Registration;
		Registration.Type = EInputPreProcessorType::PreGame;
		Registration.Priority = 0;
		FSlateApplication::Get().RegisterInputPreProcessor(TaggedInputProcessor, Registration);
	}
	return Handle;
}

void UUIControlComponent::ReleaseTaggedInputCapture(FGuid Handle)
{
	if (!Handle.IsValid() || Handle != TaggedCaptureHandle || bReleasingTaggedCapture) { return; }
	TStrongObjectPtr<UUIControlComponent> Self(this);
	TGuardValue<bool> Guard(bReleasingTaggedCapture, true);
	CancelTaggedInputPresses();
	const auto Context = TaggedCaptureSettings.MappingContext;
	TaggedCaptureHandle.Invalidate();
	TaggedCaptureOwner.Reset();
	TaggedCapturePage.Reset();
	TaggedCaptureCallback.Unbind();
	TaggedCaptureSettings = {};
	for (const auto& Pair : TaggedCaptureKeys)
	{ if (TaggedDownKeys.Contains(Pair.Key)) { TaggedReleaseFence.Add(Pair.Key); } }
	TaggedCaptureKeys.Reset();
	if (auto* PC = GetOwningPlayerController())
	{
		if (auto* Local = PC->GetLocalPlayer())
		{
			if (auto* Subsystem = Local->GetSubsystem<UEnhancedInputLocalPlayerSubsystem>())
			{
				FModifyContextOptions Options;
				Options.bForceImmediately = true;
				Options.bIgnoreAllPressedKeysUntilRelease = true;
				Subsystem->RemoveMappingContext(Context, Options);
			}
		}
	}
}

void UUIControlComponent::EndTaggedInputCapture()
{
	ReleaseTaggedInputCapture(TaggedCaptureHandle);
	if (TaggedInputProcessor && FSlateApplication::IsInitialized()) { FSlateApplication::Get().UnregisterInputPreProcessor(TaggedInputProcessor); }
	TaggedInputProcessor.Reset();
	TaggedDownKeys.Reset();
	TaggedReleaseFence.Reset();
}

bool UUIControlComponent::IsTaggedInputCaptureValid(FGuid Handle) const
{
	return Handle.IsValid() && Handle == TaggedCaptureHandle && TaggedCaptureOwner.IsValid() && TaggedCapturePage.IsValid() && !bEndingUIControl;
}

bool UUIControlComponent::HasTaggedInputControl() const
{
	return IsTaggedInputCaptureValid(TaggedCaptureHandle) && TaggedCapturePage.Get() == GetTopInteractiveWidget();
}

bool UUIControlComponent::IsTaggedInputCaptureActive(FGuid Handle) const
{
	return bTaggedCaptureFocused && IsTaggedInputCaptureValid(Handle) && HasTaggedInputControl() && RootLayout && RootLayout->IsInViewport() &&
		RootLayout->IsVisible() && TaggedCapturePage->IsVisible() && GetWorld() && !GetWorld()->IsPaused();
}

TArray<FKey> UUIControlComponent::GetCapturedInputKeys(FGuid Handle, FGameplayTag Tag) const
{
	TArray<FKey> Keys;
	if (IsTaggedInputCaptureValid(Handle))
	{
		for (const auto& Pair : TaggedCaptureKeys) { if (Pair.Value == Tag) { Keys.Add(Pair.Key); } }
	}
	Keys.Sort([](const FKey& A, const FKey& B) { return A.GetFName().LexicalLess(B.GetFName()); });
	return Keys;
}

void UUIControlComponent::CancelTaggedInputPresses()
{
	if (bCancellingTaggedPresses || TaggedActivePresses.IsEmpty()) { return; }
	TStrongObjectPtr<UUIControlComponent> Self(this);
	TGuardValue<bool> Guard(bCancellingTaggedPresses, true);
	const auto Presses = MoveTemp(TaggedActivePresses);
	TaggedActivePresses.Reset();
	for (const auto& Pair : Presses)
	{ if (TaggedDownKeys.Contains(Pair.Key)) { TaggedReleaseFence.Add(Pair.Key); } }
	const auto Callback = TaggedCaptureCallback;
	for (const auto& Pair : Presses)
	{
		auto Event = Pair.Value;
		Event.Phase = ETaggedInputPhase::Cancelled;
		Callback.ExecuteIfBound(Event);
	}
}

void UUIControlComponent::UpdateTaggedInputCaptureFocus(bool bFocused)
{
	bTaggedCaptureFocused = bFocused;
	if (!IsTaggedInputCaptureActive(TaggedCaptureHandle)) { CancelTaggedInputPresses(); }
}

bool UUIControlComponent::RouteTaggedCaptureKey(UWidgetBase* Source, FKey Key, bool bPressed, bool bRepeat, bool bOwnsFocus)
{
	TStrongObjectPtr<UUIControlComponent> Self(this);
	// Leave disabled mouse presses to the blocker, without starting a tagged press.
	if (bPressed && Key.IsMouseButton() && !IsWidgetMouseActive()) { return false; }
	const bool bWasDown = TaggedDownKeys.Contains(Key);
	if (bPressed) { TaggedDownKeys.Add(Key); } else { TaggedDownKeys.Remove(Key); }
	if (TaggedCaptureHandle.IsValid()) { UpdateTaggedInputCaptureFocus(Source && Source == TaggedCapturePage.Get()); }
	if (TaggedReleaseFence.Contains(Key))
	{
		if (!bPressed) { TaggedReleaseFence.Remove(Key); }
		return bOwnsFocus;
	}
	if (bCancellingTaggedPresses || bReleasingTaggedCapture || !Source || Source != TaggedCapturePage.Get() ||
		!IsTaggedInputCaptureActive(TaggedCaptureHandle)) { return false; }
	const auto* Tag = TaggedCaptureKeys.Find(Key);
	if (!Tag) { return false; }
	if (Key.IsMouseButton() && !IsWidgetMouseActive() && !TaggedActivePresses.Contains(Key)) { return false; }
	const auto Callback = TaggedCaptureCallback;
	if (bPressed && !bRepeat && !bWasDown)
	{
		FTaggedInputEvent Event;
		Event.InputTag = *Tag;
		Event.SourceID = TaggedCaptureHandle;
		Event.PressID = FGuid::NewGuid();
		TaggedActivePresses.Add(Key, Event);
		Callback.ExecuteIfBound(Event);
	}
	else if (!bPressed)
	{
		if (const auto* Press = TaggedActivePresses.Find(Key))
		{
			auto Event = *Press;
			TaggedActivePresses.Remove(Key);
			Event.Phase = ETaggedInputPhase::Released;
			Callback.ExecuteIfBound(Event);
		}
	}
	return true;
}
