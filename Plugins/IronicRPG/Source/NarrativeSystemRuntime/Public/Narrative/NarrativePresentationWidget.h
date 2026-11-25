// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "Widgets/WidgetBase.h"
#include "NarrativePresentationWidget.generated.h"

class UNarrativeUIRequest;
struct FWidgetAnimationState;

UENUM(BlueprintType)
enum class ENarrativeUIResult : uint8 { Completed, Cancelled, Failed };

// A narrative-owned interactive page. Blueprint owns its visuals; the request owns Graph continuation.
UCLASS(Abstract, Blueprintable)
class NARRATIVESYSTEMRUNTIME_API UNarrativePresentationWidget : public UWidgetBase
{
	GENERATED_BODY()
	friend class UNarrativeUIRequest;

public:
	// Enable after the required introduction/content animation. Confirmation starts disabled.
	UFUNCTION(BlueprintCallable, Category="Narrative|Presentation")
	void SetCanConfirm(bool bEnabled);

	UFUNCTION(BlueprintPure, Category="Narrative|Presentation")
	bool CanConfirmPresentation() const;

	// Call after all required content and exit animations. Safe to call repeatedly; never closes another page.
	UFUNCTION(BlueprintCallable, Category="Narrative|Presentation")
	void CompletePresentation();

	UFUNCTION(BlueprintPure, Category="Narrative|Presentation")
	UObject* GetPresentationContext() const { return ContextData; }

	UFUNCTION(BlueprintPure, Category="Narrative|Presentation")
	FGameplayTag GetPresentationTag() const { return PresentationTag; }

	virtual bool Confirm_Implementation() override;
	virtual void Cancel_Implementation() override;

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;

	// Called once when this page first becomes foreground, after ownership and completion routing are ready.
	UFUNCTION(BlueprintNativeEvent, Category="Narrative|Presentation")
	void OnPresentationStarted();
	virtual void OnPresentationStarted_Implementation() {}

	// Override to play an exit animation, then call CompletePresentation. Default completes immediately.
	UFUNCTION(BlueprintNativeEvent, Category="Narrative|Presentation")
	void OnPresentationConfirmed();
	virtual void OnPresentationConfirmed_Implementation();

	// Also covers System/Modal overlays. Blueprint timers or other asynchronous content should follow this state.
	UFUNCTION(BlueprintImplementableEvent, Category="Narrative|Presentation")
	void OnPresentationActiveChanged(bool bIsActive);

private:
	void Activate(bool bActive);
	void Detach();
	void SuspendAnimations();

private:
	TWeakObjectPtr<UNarrativeUIRequest> Request;
	UPROPERTY(Transient)
	TObjectPtr<UObject> ContextData;
	FGameplayTag PresentationTag;
	TArray<TWeakPtr<FWidgetAnimationState>> SuspendedAnimations;
	bool bCanConfirmPresentation = false;
	bool bConfirmed = false;
	bool bStarted = false;
	bool bActive = false;
	bool bAllowPresentationCancel = false;
	uint64 ActivatedFrame = 0;
};
