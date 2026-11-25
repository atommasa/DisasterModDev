// Copyright Ironic Studio. All Rights Reserved.

#include "Widgets/DialogueTransitionWidget.h"
#include "Animation/WidgetAnimation.h"
#include "Animation/WidgetAnimationState.h"
#include "MovieScene.h"

void UDialogueTransitionWidget::NativeOnInitialized()
{
	Super::NativeOnInitialized();
	SetIsFocusable(false);
	SetVisibility(ESlateVisibility::HitTestInvisible);
	OnAnimationFinishedPlaying().AddUObject(this, &UDialogueTransitionWidget::AnimationFinished);
}

bool UDialogueTransitionWidget::ValidateTransition(FString& Diagnostic) const
{
	if (!TransitionInAnimation || !TransitionOutAnimation)
	{
		Diagnostic = TEXT("Transition widget requires TransitionInAnimation and TransitionOutAnimation.");
		return false;
	}
	for (const UWidgetAnimation* Animation : { TransitionInAnimation.Get(), TransitionOutAnimation.Get() })
	{
		if (!Animation->GetMovieScene()) { Diagnostic = TEXT("Transition animation has no MovieScene."); return false; }
		const float Length = Animation->GetEndTime() - Animation->GetStartTime();
		if (!FMath::IsFinite(Length) || Length <= Animation->GetMovieScene()->GetTickResolution().AsInterval())
		{
			Diagnostic = TEXT("Transition animations require at least two evaluation ticks and a finite duration.");
			return false;
		}
	}
	return true;
}

UWidgetAnimation* UDialogueTransitionWidget::AnimationFor(EScreenTransitionDirection Direction) const
{
	return Direction == EScreenTransitionDirection::FadeOut ? TransitionInAnimation : TransitionOutAnimation;
}

float UDialogueTransitionWidget::GetTransitionDuration(EScreenTransitionDirection Direction) const
{
	const UWidgetAnimation* Animation = AnimationFor(Direction);
	return Animation ? Animation->GetEndTime() - Animation->GetStartTime() : 0;
}

bool UDialogueTransitionWidget::PlayTransition(EScreenTransitionDirection Direction, float Speed, FString& Diagnostic)
{
	if (!ValidateTransition(Diagnostic) || !FMath::IsFinite(Speed) || Speed <= 0)
	{
		if (Diagnostic.IsEmpty()) { Diagnostic = TEXT("Transition animation speed must be finite and positive."); }
		return false;
	}
	CancelTransition();
	bFinished = false;
	bSucceeded = false;
	RunningAnimation = AnimationFor(Direction);
	AnimationHandle = PlayAnimation(RunningAnimation.Get(), RunningAnimation->GetStartTime(), 1, EUMGSequencePlayMode::Forward, Speed, false);
	if (!AnimationHandle.IsValid())
	{
		Diagnostic = TEXT("Could not start the transition widget animation.");
		return false;
	}
	return true;
}

bool UDialogueTransitionWidget::ApplyTransitionEndpoint(bool bCovered, FString& Diagnostic)
{
	if (!ValidateTransition(Diagnostic)) { return false; }
	CancelTransition();
	// Evaluate the canonical cover animation before attaching the overlay, including transformed child widgets.
	PlayAnimation(TransitionInAnimation, bCovered ? TransitionInAnimation->GetEndTime() : TransitionInAnimation->GetStartTime(),
		1, EUMGSequencePlayMode::Forward, 1, false);
	FlushAnimations();
	PauseAnimation(TransitionInAnimation);
	return true;
}

void UDialogueTransitionWidget::AnimationFinished(FWidgetAnimationState& AnimationState)
{
	if (&AnimationState != AnimationHandle.GetAnimationState() || !RunningAnimation.IsValid()) { return; }
	const FQualifiedFrameTime Time = AnimationState.GetCurrentTime();
	const double Position = Time.AsSeconds() - RunningAnimation->GetStartTime();
	const double Length = RunningAnimation->GetEndTime() - RunningAnimation->GetStartTime();
	// StopAnimation resets to the animation's start; it must not report a successful cover/reveal.
	bSucceeded = Position > 0 && Position + Time.Rate.AsInterval() + KINDA_SMALL_NUMBER >= Length;
	bFinished = true;
	AnimationHandle = FWidgetAnimationHandle();
	RunningAnimation.Reset();
}

void UDialogueTransitionWidget::CancelTransition()
{
	UWidgetAnimation* Animation = RunningAnimation.Get();
	AnimationHandle = FWidgetAnimationHandle();
	RunningAnimation.Reset();
	bFinished = true;
	bSucceeded = false;
	if (Animation) { StopAnimation(Animation); }
}

void UDialogueTransitionWidget::NativeDestruct()
{
	CancelTransition();
	Super::NativeDestruct();
}
