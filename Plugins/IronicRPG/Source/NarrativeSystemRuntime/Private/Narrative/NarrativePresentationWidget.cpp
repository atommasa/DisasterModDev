// Copyright Ironic Studio. All Rights Reserved.
#include "Narrative/NarrativePresentationWidget.h"
#include "NarrativeUIRequest.h"
#include "Animation/WidgetAnimation.h"
#include "Animation/WidgetAnimationState.h"
#include "UObject/UnrealType.h"
#include "UObject/StrongObjectPtr.h"

void UNarrativePresentationWidget::NativeOnInitialized()
{
	TStrongObjectPtr<UNarrativePresentationWidget> Self(this);
	Super::NativeOnInitialized();
}

void UNarrativePresentationWidget::NativeConstruct()
{
	TStrongObjectPtr<UNarrativePresentationWidget> Self(this);
	Super::NativeConstruct();
}

void UNarrativePresentationWidget::SetCanConfirm(bool bEnabled) { bCanConfirmPresentation = bEnabled; }

bool UNarrativePresentationWidget::CanConfirmPresentation() const
{
	return bCanConfirmPresentation && !bConfirmed && bActive && GFrameCounter > ActivatedFrame &&
		Request.IsValid() && !Request->bPending && Request->IsForeground();
}

bool UNarrativePresentationWidget::Confirm_Implementation()
{
	if (!CanConfirmPresentation()) { return false; }
	TStrongObjectPtr<UNarrativePresentationWidget> Self(this);
	bConfirmed = true;
	OnPresentationConfirmed();
	return true;
}

void UNarrativePresentationWidget::OnPresentationConfirmed_Implementation() { CompletePresentation(); }

void UNarrativePresentationWidget::CompletePresentation()
{
	if (Request.IsValid()) { Request->Resolve(ENarrativeUIResult::Completed); }
}

void UNarrativePresentationWidget::Cancel_Implementation()
{
	if (bAllowPresentationCancel && bActive && GFrameCounter > ActivatedFrame && Request.IsValid() && Request->IsForeground())
	{ Request->Resolve(ENarrativeUIResult::Cancelled); }
}

void UNarrativePresentationWidget::SuspendAnimations()
{
	// Authored UMG animations are reflected properties, including inherited BindWidgetAnim fields.
	for (TFieldIterator<FObjectProperty> It(GetClass()); It; ++It)
	{
		const auto* Animation = Cast<UWidgetAnimation>(It->GetObjectPropertyValue_InContainer(this));
		const auto State = Animation ? GetAnimationState(Animation) : nullptr;
		if (State && State->GetPlaybackStatus() == EMovieScenePlayerStatus::Playing)
		{
			SuspendedAnimations.AddUnique(State);
			State->Pause();
			// UE 5.8 Pause evaluates a stopped context; retain a distinct resumable status for our own suspension.
			State->SetPlaybackStatus(EMovieScenePlayerStatus::Paused);
		}
	}
}

void UNarrativePresentationWidget::Activate(bool bNewActive)
{
	TStrongObjectPtr<UNarrativePresentationWidget> Self(this);
	if (bActive == bNewActive)
	{
		if (!bNewActive) { SuspendAnimations(); }
		return;
	}
	bActive = bNewActive;
	if (!bActive) { SuspendAnimations(); }
	else
	{
		ActivatedFrame = GFrameCounter;
		for (const auto& Weak : SuspendedAnimations)
		{
			const auto State = Weak.Pin();
			if (State && State == GetAnimationState(State->GetAnimation()) && State->GetPlaybackStatus() == EMovieScenePlayerStatus::Paused)
			{ State->SetPlaybackStatus(EMovieScenePlayerStatus::Playing); }
		}
		SuspendedAnimations.Reset();
	}
	OnPresentationActiveChanged(bActive);
	if (Request.IsValid() && bActive && !bStarted)
	{
		bStarted = true;
		OnPresentationStarted();
	}
}

void UNarrativePresentationWidget::Detach()
{
	Request.Reset();
	bActive = false;
	bCanConfirmPresentation = false;
	SuspendedAnimations.Reset();
	StopAllAnimations();
}
