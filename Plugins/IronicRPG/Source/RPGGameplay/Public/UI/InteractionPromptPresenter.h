// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "Blueprint/UserWidget.h"
#include "InteractionPromptPresenter.generated.h"

class UInteractionControlComponent;
struct FInteractionViewSnapshot;

/** Mounts the prompt for the owning player's current interaction focus inside the gameplay HUD. */
UCLASS()
class RPGGAMEPLAY_API UInteractionPromptPresenter : public UUserWidget
{
	GENERATED_BODY()

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void NativeDestruct() override;

private:
	UFUNCTION()
	void HandleInteractionViewChanged(const FInteractionViewSnapshot& Snapshot);

private:
	TWeakObjectPtr<UInteractionControlComponent> InteractionControl;
};
