// Copyright Ironic Studio. All Rights Reserved.

#include "Transitions/ScreenTransitionSubsystem.h"
#include "Widgets/DialogueTransitionWidget.h"
#include "Curves/CurveFloat.h"
#include "Engine/GameInstance.h"
#include "Engine/GameViewportClient.h"
#include "GameFramework/PlayerController.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/Material.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Images/SImage.h"
#include "Brushes/SlateColorBrush.h"

namespace ScreenTransition
{
	bool IsPlayerValid(const UGameInstance* Game, const APlayerController* Player)
	{
		return IsValid(Player) && Player->IsLocalController() && Player->GetGameInstance() == Game && !Player->IsActorBeingDestroyed();
	}

}

void UScreenTransitionSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UScreenTransitionSubsystem::TickTransition));
}

void UScreenTransitionSubsystem::Deinitialize()
{
	bShuttingDown = true;
	ReleaseTransition(Lease);
	FTSTicker::GetCoreTicker().RemoveTicker(Ticker);
	Super::Deinitialize();
}

bool UScreenTransitionSubsystem::IsTransitionValid(FScreenTransitionHandle Handle) const
{
	return Handle.IsValid() && Handle == Lease && RequestOwner.IsValid();
}

FScreenTransitionHandle UScreenTransitionSubsystem::AcquireTransition(UObject* Owner, APlayerController* Player, FString& Diagnostic)
{
	Diagnostic.Reset();
	if (bShuttingDown || bMutating || !IsValid(Owner) || !ScreenTransition::IsPlayerValid(GetGameInstance(), Player))
	{
		Diagnostic = TEXT("A live owner and local player from this GameInstance are required for a screen transition.");
		return FScreenTransitionHandle();
	}
	if (Lease.IsValid() && !RequestOwner.IsValid()) { ReleaseTransition(Lease); }
	if (Lease.IsValid())
	{
		if (RequestOwner.Get() == Owner) { return Lease; }
		Diagnostic = TEXT("Another owner holds the screen transition. Release or explicitly transfer it first.");
		return FScreenTransitionHandle();
	}
	Lease.Id = FGuid::NewGuid();
	RequestOwner = Owner;
	PresentationPlayer = Player;
	return Lease;
}

bool UScreenTransitionSubsystem::ValidateAppearance(const FScreenTransitionAppearance& Appearance, FString& Diagnostic) const
{
	if (Appearance.Mode != EScreenTransitionRenderMode::Material && Appearance.Mode != EScreenTransitionRenderMode::Widget)
	{
		Diagnostic = TEXT("Unknown screen transition rendering mode.");
		return false;
	}
	if (Appearance.Mode == EScreenTransitionRenderMode::Widget)
	{
		if (!Appearance.WidgetClass || Appearance.WidgetClass->HasAnyClassFlags(CLASS_Abstract))
		{
			Diagnostic = TEXT("Widget transitions require a concrete DialogueTransitionWidget class.");
			return false;
		}
		return true;
	}
	if (!Appearance.Material)
	{
		if (FMath::IsFinite(Appearance.Color.R) && FMath::IsFinite(Appearance.Color.G) && FMath::IsFinite(Appearance.Color.B)) { return true; }
		Diagnostic = TEXT("Transition color must be finite.");
		return false;
	}
	if (!Appearance.Material->GetMaterial() || Appearance.Material->GetMaterial()->MaterialDomain != MD_UI)
	{
		Diagnostic = TEXT("Screen transition materials must use the User Interface material domain.");
		return false;
	}
	return Appearance.Parameters.Validate(Appearance.Material, Diagnostic);
}

bool UScreenTransitionSubsystem::CreatePresentation(APlayerController* Player, bool bInitiallyCovered, FString& Diagnostic)
{
	UGameViewportClient* Viewport = GetGameInstance()->GetGameViewportClient();
	if (!Viewport || !ScreenTransition::IsPlayerValid(GetGameInstance(), Player))
	{
		Diagnostic = TEXT("Screen transition has no valid local viewport.");
		return false;
	}
	const FScreenTransitionHandle Request = Lease;
	RemovePresentation();
	if (!IsTransitionValid(Request)) { Diagnostic = TEXT("Transition was released while replacing its presentation."); return false; }
	if (ActiveAppearance.Mode == EScreenTransitionRenderMode::Widget)
	{
		TStrongObjectPtr<UDialogueTransitionWidget> Widget(CreateWidget<UDialogueTransitionWidget>(Player, ActiveAppearance.WidgetClass));
		if (!Widget.IsValid()) { Diagnostic = TEXT("Could not create transition widget."); return false; }
		const TSharedRef<SWidget> Content = Widget->TakeWidget();
		if (!IsTransitionValid(Request)) { Diagnostic = TEXT("Transition was released while creating its widget."); return false; }
		if (!Widget->ApplyTransitionEndpoint(bInitiallyCovered, Diagnostic)) { return false; }
		if (!IsTransitionValid(Request)) { Diagnostic = TEXT("Transition was released while initializing its widget."); return false; }
		TransitionWidget = Widget.Get();
		ViewportContent = Content;
	}
	else
	{
		MaterialBrush = FSlateColorBrush(FLinearColor::White);
		if (ActiveAppearance.Material)
		{
			DynamicMaterial = ActiveAppearance.Parameters.CreateDynamicMaterial(this, ActiveAppearance.Material, Diagnostic);
			if (!DynamicMaterial) { return false; }
			MaterialBrush.SetResourceObject(DynamicMaterial);
		}
		ViewportContent = SNew(SImage).Image(&MaterialBrush).ColorAndOpacity_Lambda([this]()
		{
			return GetPresentationTint();
		});
	}
	ViewportContent->SetVisibility(EVisibility::HitTestInvisible);
	PresentationPlayer = Player;
	PresentationViewport = Viewport;
	SetOpacity(bInitiallyCovered ? 1.0f : 0.0f);
	Viewport->AddViewportWidgetContent(ViewportContent.ToSharedRef(), 9000);
	return true;
}

void UScreenTransitionSubsystem::RemovePresentation()
{
	// Widget destruction may invoke Blueprint code; acquiring another overlay must wait for cleanup.
	TGuardValue<bool> Guard(bMutating, true);
	if (TransitionWidget) { TransitionWidget->CancelTransition(); }
	if (UGameViewportClient* Viewport = PresentationViewport.Get(); Viewport && ViewportContent.IsValid())
	{
		Viewport->RemoveViewportWidgetContent(ViewportContent.ToSharedRef());
	}
	ViewportContent.Reset();
	PresentationViewport.Reset();
	TransitionWidget = nullptr;
	DynamicMaterial = nullptr;
	MaterialBrush.SetResourceObject(nullptr);
}

void UScreenTransitionSubsystem::SetOpacity(float Value)
{
	Opacity = FMath::Clamp(Value, 0.0f, 1.0f);
}

bool UScreenTransitionSubsystem::PlayTransition(FScreenTransitionHandle Handle, FGuid PlaybackId, EScreenTransitionDirection Direction,
	UDialogueTransitionStyle* Style, const FScreenTransitionPlayback& Playback, const FMaterialParameterOverrides& Overrides, FString& Diagnostic)
{
	Diagnostic.Reset();
	if (bMutating || !IsTransitionValid(Handle) || !PlaybackId.IsValid())
	{
		Diagnostic = TEXT("Transition lease or playback identity is invalid, or a transition callback is still executing.");
		return false;
	}
	if (Direction != EScreenTransitionDirection::FadeOut && Direction != EScreenTransitionDirection::FadeIn)
	{
		Diagnostic = TEXT("Unknown screen transition direction.");
		return false;
	}
	TGuardValue<bool> Guard(bMutating, true);
	const bool bReuse = Direction == EScreenTransitionDirection::FadeIn && bHasAppearance;
	TStrongObjectPtr<UDialogueTransitionStyle> StyleGuard(Style);
	TArray<TStrongObjectPtr<UObject>> LoadedTextures;
	FScreenTransitionAppearance Candidate = bReuse ? ActiveAppearance : (Style ? Style->Appearance : FScreenTransitionAppearance());
	if (!bReuse)
	{
		FMaterialParameterOverrides NodeParameters = Overrides;
		// Transition requests resolve their optional textures before creating a presentation.
		// Appearance uses the same paths through its existing asynchronous bundle loading instead.
		if (Candidate.Mode == EScreenTransitionRenderMode::Material && Candidate.Material)
		{
			TArray<FSoftObjectPath> Paths;
			Candidate.Parameters.GatherResourcePaths(Paths);
			NodeParameters.GatherResourcePaths(Paths);
			for (const FSoftObjectPath& Path : Paths) { LoadedTextures.Emplace(Path.TryLoad()); }
		}
		// Validate both levels before merging so a higher-priority value cannot conceal invalid authoring.
		if (!ValidateAppearance(Candidate, Diagnostic)) { return false; }
		if (Candidate.Mode == EScreenTransitionRenderMode::Material && Candidate.Material &&
			!NodeParameters.Validate(Candidate.Material, Diagnostic)) { return false; }
		Candidate.Parameters.MergeOverrides(NodeParameters);
	}
	if (!ValidateAppearance(Candidate, Diagnostic)) { return false; }
	if (!FMath::IsFinite(Playback.Duration) || Playback.Duration < 0 || !FMath::IsFinite(Playback.PlaybackSpeed) || Playback.PlaybackSpeed <= 0)
	{
		Diagnostic = TEXT("Transition duration and animation speed must be finite and within their valid ranges.");
		return false;
	}
	if (bPlaying && ActiveAppearance.Mode == EScreenTransitionRenderMode::Widget)
	{
		Diagnostic = TEXT("Wait for the current widget transition before starting another animation.");
		return false;
	}
	if (bPlaying && Candidate.Mode != ActiveAppearance.Mode)
	{
		Diagnostic = TEXT("Wait for the current fade before switching between material and widget rendering.");
		return false;
	}
	const FGuid PreviousOperation = Operation;
	const bool bInterrupted = bPlaying;
	const bool bPreviouslyCovered = bCovered;
	const bool bHadAppearance = bHasAppearance;
	const float PreviousOpacity = Opacity;
	if (!bReuse)
	{
		ActiveAppearance = Candidate;
		const bool bInitiallyCovered = bPreviouslyCovered || Direction == EScreenTransitionDirection::FadeIn;
		if (!CreatePresentation(PresentationPlayer.Get(), bInitiallyCovered, Diagnostic))
		{
			bHasAppearance = false;
			bCovered = false;
			if (bPlaying) { Complete(EScreenTransitionResult::Failed, Diagnostic); }
			return false;
		}
		bHasAppearance = true;
		if (bHadAppearance) { SetOpacity(PreviousOpacity); }
	}
	if (!IsTransitionValid(Handle)) { Diagnostic = TEXT("Transition was cancelled during initialization."); return false; }
	ActivePlayback = Playback;
	ActiveDirection = Direction;
	Operation = PlaybackId;
	StartOpacity = Opacity;
	TargetOpacity = Direction == EScreenTransitionDirection::FadeOut ? 1.0f : 0.0f;
	Elapsed = 0;
	bPlaying = true;
	bCovered = false;
	if (bInterrupted) { Broadcast(Handle, PreviousOperation, EScreenTransitionResult::Cancelled, TEXT("Replaced by another fade.")); }
	if (!IsTransitionValid(Handle)) { Diagnostic = TEXT("Transition was cancelled while replacing playback."); return false; }
	if (bPreviouslyCovered && Direction == EScreenTransitionDirection::FadeOut)
	{
		SetOpacity(1);
		Complete(EScreenTransitionResult::Completed);
	}
	else if (TransitionWidget)
	{
		TStrongObjectPtr<UDialogueTransitionWidget> Widget(TransitionWidget);
		WidgetDeadline = Widget->GetTransitionDuration(Direction) / Playback.PlaybackSpeed + 2.0f;
		if (!Widget->PlayTransition(Direction, Playback.PlaybackSpeed, Diagnostic))
		{
			Complete(EScreenTransitionResult::Failed, Diagnostic);
			return false;
		}
		if (!IsTransitionValid(Handle)) { Diagnostic = TEXT("Transition was cancelled while starting its animation."); return false; }
	}
	else if (Playback.Duration <= 0 || FMath::IsNearlyEqual(StartOpacity, TargetOpacity))
	{
		SetOpacity(TargetOpacity);
		Complete(EScreenTransitionResult::Completed);
	}
	return true;
}

bool UScreenTransitionSubsystem::TickTransition(float DeltaTime)
{
	if (!Lease.IsValid()) { return true; }
	if (!RequestOwner.IsValid()) { ReleaseTransition(Lease); return true; }
	if (!bPlaying) { return true; }
	Elapsed += FMath::Max(0.0f, DeltaTime);
	if (TransitionWidget)
	{
		if (TransitionWidget->HasTransitionFinished())
		{
			const bool bSucceeded = TransitionWidget->DidTransitionSucceed();
			if (bSucceeded) { SetOpacity(TargetOpacity); }
			Complete(bSucceeded ? EScreenTransitionResult::Completed : EScreenTransitionResult::Failed,
				bSucceeded ? FString() : TEXT("Transition widget animation stopped before its endpoint."));
		}
		else if (Elapsed > WidgetDeadline) { Complete(EScreenTransitionResult::Failed, TEXT("Transition widget animation did not finish.")); }
		return true;
	}
	const float Time = FMath::Clamp(Elapsed / ActivePlayback.Duration, 0.0f, 1.0f);
	float Alpha = ActivePlayback.Curve ? ActivePlayback.Curve->GetFloatValue(Time) : Time;
	if (!FMath::IsFinite(Alpha)) { Complete(EScreenTransitionResult::Failed, TEXT("Transition curve produced an invalid value.")); return true; }
	if (Time >= 1) { Alpha = 1; }
	SetOpacity(FMath::Lerp(StartOpacity, TargetOpacity, FMath::Clamp(Alpha, 0.0f, 1.0f)));
	if (Time >= 1) { Complete(EScreenTransitionResult::Completed); }
	return true;
}

void UScreenTransitionSubsystem::Broadcast(FScreenTransitionHandle Handle, FGuid PlaybackId,
	EScreenTransitionResult Result, const FString& Diagnostic)
{
	const FString Message = Diagnostic;
	Finished.Broadcast(Handle, PlaybackId, Result, Message);
	OnTransitionFinished.Broadcast(Handle, PlaybackId, Result, Message);
}

void UScreenTransitionSubsystem::Complete(EScreenTransitionResult Result, const FString& Diagnostic)
{
	if (!bPlaying) { return; }
	const FGuid CompletedOperation = Operation;
	const FScreenTransitionHandle CompletedLease = Lease;
	bPlaying = false;
	Operation.Invalidate();
	bCovered = Result == EScreenTransitionResult::Completed && ActiveDirection == EScreenTransitionDirection::FadeOut;
	if (!bCovered) { RemovePresentation(); bHasAppearance = false; }
	Broadcast(CompletedLease, CompletedOperation, Result, Diagnostic);
}

bool UScreenTransitionSubsystem::ReleaseTransition(FScreenTransitionHandle Handle)
{
	if (!Handle.IsValid() || Handle != Lease) { return false; }
	const FGuid CancelledOperation = Operation;
	const bool bWasPlaying = bPlaying;
	Lease = FScreenTransitionHandle();
	Operation.Invalidate();
	RequestOwner.Reset();
	bPlaying = false;
	bCovered = false;
	bHasAppearance = false;
	SetOpacity(0);
	RemovePresentation();
	ActiveAppearance = FScreenTransitionAppearance();
	ActivePlayback = FScreenTransitionPlayback();
	PresentationPlayer.Reset();
	if (bWasPlaying) { Broadcast(Handle, CancelledOperation, EScreenTransitionResult::Cancelled, TEXT("Transition released by its owner.")); }
	return true;
}

FScreenTransitionHandle UScreenTransitionSubsystem::TransferTransition(FScreenTransitionHandle Handle, UObject* NewOwner)
{
	if (bMutating || !IsTransitionValid(Handle) || !IsValid(NewOwner) || bPlaying || !bCovered) { return FScreenTransitionHandle(); }
	RequestOwner = NewOwner;
	Lease.Id = FGuid::NewGuid();
	return Lease;
}

bool UScreenTransitionSubsystem::ReattachCoveredTransition(FScreenTransitionHandle Handle, APlayerController* Player, FString& Diagnostic)
{
	if (bMutating || !IsTransitionValid(Handle) || bPlaying || !bCovered)
	{
		Diagnostic = TEXT("Only a held, covered transition can be reattached.");
		return false;
	}
	TGuardValue<bool> Guard(bMutating, true);
	return CreatePresentation(Player, true, Diagnostic);
}

FLinearColor UScreenTransitionSubsystem::GetPresentationTint() const
{
	return DynamicMaterial ? FLinearColor(1, 1, 1, Opacity) :
		FLinearColor(ActiveAppearance.Color.R, ActiveAppearance.Color.G, ActiveAppearance.Color.B, Opacity);
}
