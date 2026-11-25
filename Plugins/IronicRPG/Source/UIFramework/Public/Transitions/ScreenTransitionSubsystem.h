// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "Containers/Ticker.h"
#include "Styling/SlateBrush.h"
#include "Transitions/DialogueTransitionStyle.h"
#include "ScreenTransitionSubsystem.generated.h"

class APlayerController;
class UDialogueTransitionWidget;
class UGameViewportClient;
class UMaterialInstanceDynamic;
class SWidget;

// Owns one passive viewport overlay, below LoadingScreen (10000) and above ordinary Root Layouts.
UCLASS()
class UIFRAMEWORK_API UScreenTransitionSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;

	UFUNCTION(BlueprintCallable, Category="UI|Transition")
	FScreenTransitionHandle AcquireTransition(UObject* Owner, APlayerController* Player, FString& Diagnostic);

	// PlaybackId is supplied before playback, so even immediate completion has an unambiguous identity.
	UFUNCTION(BlueprintCallable, Category="UI|Transition")
	bool PlayTransition(FScreenTransitionHandle Handle, FGuid PlaybackId, EScreenTransitionDirection Direction,
		UDialogueTransitionStyle* Style, const FScreenTransitionPlayback& Playback,
		const FMaterialParameterOverrides& Overrides, FString& Diagnostic);

	UFUNCTION(BlueprintCallable, Category="UI|Transition")
	bool ReleaseTransition(FScreenTransitionHandle Handle);

	// Only a completed, fully covered transition can be handed to a longer-lived flow.
	UFUNCTION(BlueprintCallable, Category="UI|Transition")
	FScreenTransitionHandle TransferTransition(FScreenTransitionHandle Handle, UObject* NewOwner);

	// Rebuilds the covered presentation for a new local player; travel orchestration remains external.
	UFUNCTION(BlueprintCallable, Category="UI|Transition")
	bool ReattachCoveredTransition(FScreenTransitionHandle Handle, APlayerController* Player, FString& Diagnostic);

	UFUNCTION(BlueprintPure, Category="UI|Transition")
	bool IsTransitionValid(FScreenTransitionHandle Handle) const;

	UFUNCTION(BlueprintPure, Category="UI|Transition")
	bool IsCovered() const { return bCovered; }

	UFUNCTION(BlueprintPure, Category="UI|Transition")
	bool IsPlaying() const { return bPlaying; }

	UFUNCTION(BlueprintPure, Category="UI|Transition")
	float GetTransitionOpacity() const { return Opacity; }

	// The rendered tint is white for a material and uses Color for a solid overlay; alpha follows the fade.
	FLinearColor GetPresentationTint() const;
	UMaterialInstanceDynamic* GetTransitionMaterial() const { return DynamicMaterial; }
	UDialogueTransitionWidget* GetTransitionWidget() const { return TransitionWidget; }
	FScreenTransitionFinished& OnFinished() { return Finished; }

public:
	UPROPERTY(BlueprintAssignable, Category="UI|Transition")
	FScreenTransitionEvent OnTransitionFinished;

private:
	bool TickTransition(float DeltaTime);
	bool CreatePresentation(APlayerController* Player, bool bInitiallyCovered, FString& Diagnostic);
	bool ValidateAppearance(const FScreenTransitionAppearance& Appearance, FString& Diagnostic) const;
	void RemovePresentation();
	void SetOpacity(float Value);
	void Complete(EScreenTransitionResult Result, const FString& Diagnostic = FString());
	void Broadcast(FScreenTransitionHandle Handle, FGuid PlaybackId, EScreenTransitionResult Result, const FString& Diagnostic);

private:
	UPROPERTY(Transient)
	FScreenTransitionAppearance ActiveAppearance;

	UPROPERTY(Transient)
	FScreenTransitionPlayback ActivePlayback;

	UPROPERTY(Transient)
	TObjectPtr<UDialogueTransitionWidget> TransitionWidget;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> DynamicMaterial;

	TWeakObjectPtr<UObject> RequestOwner;
	TWeakObjectPtr<APlayerController> PresentationPlayer;
	TWeakObjectPtr<UGameViewportClient> PresentationViewport;
	TSharedPtr<SWidget> ViewportContent;
	FSlateBrush MaterialBrush;
	FScreenTransitionHandle Lease;
	FGuid Operation;
	FScreenTransitionFinished Finished;
	FTSTicker::FDelegateHandle Ticker;
	EScreenTransitionDirection ActiveDirection = EScreenTransitionDirection::FadeOut;
	float Opacity = 0;
	float StartOpacity = 0;
	float TargetOpacity = 0;
	float Elapsed = 0;
	float WidgetDeadline = 0;
	bool bPlaying = false;
	bool bCovered = false;
	bool bHasAppearance = false;
	bool bMutating = false;
	bool bShuttingDown = false;
};
