// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Blueprint/UserWidget.h"
#include "Transitions/ScreenTransitionTypes.h"
#include "DialogueTransitionWidget.generated.h"

class UWidgetAnimation;
struct FWidgetAnimationState;

// Passive full-screen transition. In enters the overlay; Out leaves it.
UCLASS(Abstract, Blueprintable)
class UIFRAMEWORK_API UDialogueTransitionWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	bool ValidateTransition(FString& Diagnostic) const;
	bool PlayTransition(EScreenTransitionDirection Direction, float Speed, FString& Diagnostic);
	bool ApplyTransitionEndpoint(bool bCovered, FString& Diagnostic);
	void CancelTransition();
	bool HasTransitionFinished() const { return bFinished; }
	bool DidTransitionSucceed() const { return bSucceeded; }
	float GetTransitionDuration(EScreenTransitionDirection Direction) const;

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeDestruct() override;

protected:
	// Starts fully revealed and ends fully covered. The endpoint remains visible after playback.
	UPROPERTY(Transient, BlueprintReadOnly, Category="Transition", meta=(BindWidgetAnim))
	TObjectPtr<UWidgetAnimation> TransitionInAnimation;

	// Starts fully covered and ends fully revealed.
	UPROPERTY(Transient, BlueprintReadOnly, Category="Transition", meta=(BindWidgetAnim))
	TObjectPtr<UWidgetAnimation> TransitionOutAnimation;

private:
	void AnimationFinished(FWidgetAnimationState& AnimationState);
	UWidgetAnimation* AnimationFor(EScreenTransitionDirection Direction) const;

private:
	FWidgetAnimationHandle AnimationHandle;
	TWeakObjectPtr<UWidgetAnimation> RunningAnimation;
	bool bFinished = false;
	bool bSucceeded = false;
};
