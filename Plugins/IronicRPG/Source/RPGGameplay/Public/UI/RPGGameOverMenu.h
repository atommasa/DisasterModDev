// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "Widgets/MenuBase.h"
#include "RPGGameOverMenu.generated.h"

class UButton;
class UTextBlock;

/** The two recovery choices shown by the Game Over flow. */
UCLASS()
class RPGGAMEPLAY_API URPGGameOverMenu : public UMenuBase
{
	GENERATED_BODY()

public:
	explicit URPGGameOverMenu(const FObjectInitializer& ObjectInitializer);
	void SetActions(bool bCanContinue, bool bCanReturnToTitle, const FText& Feedback);

protected:
	virtual TSharedRef<SWidget> RebuildWidget() override;
	virtual void NativeConstruct() override;
	virtual void OnNavigationFocusChanged(UWidget* Current, UWidget* Previous) override;

private:
	UFUNCTION()
	void Continue();

	UFUNCTION()
	void ReturnToTitle();

private:
	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UButton> ContinueButton;

	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UButton> TitleButton;

	UPROPERTY(meta=(BindWidgetOptional))
	TObjectPtr<UTextBlock> StatusText;
};
