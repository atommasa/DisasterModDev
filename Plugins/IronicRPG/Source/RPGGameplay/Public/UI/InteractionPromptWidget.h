// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "Blueprint/UserWidget.h"
#include "InteractionTypes.h"
#include "InteractionPromptWidget.generated.h"

class UImage;
class UTextBlock;

/** Displays the focused interaction and provides a base for custom prompt layouts. */
UCLASS(Blueprintable)
class RPGGAMEPLAY_API UInteractionPromptWidget : public UUserWidget
{
	GENERATED_BODY()

public:
	void SetPromptView(const FInteractionFocusView& InPromptView);

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeConstruct() override;

	UFUNCTION(BlueprintImplementableEvent, Category="Interaction|Prompt")
	void OnPromptViewChanged();

protected:
	UPROPERTY(Transient, BlueprintReadOnly, Category="Interaction|Prompt")
	FInteractionFocusView PromptView;

	UPROPERTY(Transient, BlueprintReadOnly, Category="Interaction|Prompt", meta=(BindWidgetOptional))
	TObjectPtr<UTextBlock> PromptLabel;

	UPROPERTY(Transient, BlueprintReadOnly, Category="Interaction|Prompt", meta=(BindWidgetOptional))
	TObjectPtr<UImage> InputIcon;

private:
	void RefreshPrompt();
};
