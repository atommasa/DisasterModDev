// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "Narrative/NarrativePresentationWidget.h"
#include "Narrative/DialogueWidgetInterface.h"
#include "Tests/DialogueWidgetInterfaceTestTypes.h"
#include "NarrativeUITestTypes.generated.h"

class UWidgetAnimation;

UCLASS()
class UNarrativeUITestWidget : public UNarrativePresentationWidget
{
	GENERATED_BODY()

protected:
	virtual void NativeOnInitialized() override;
	virtual void OnPresentationStarted_Implementation() override;
	virtual void OnPresentationConfirmed_Implementation() override;

public:
	TSharedPtr<const FWidgetAnimationState> GetTestAnimationState() const;

public:
	TFunction<void(UNarrativeUITestWidget*)> OnStart;
	TFunction<void(UNarrativeUITestWidget*)> OnInit;
	TFunction<void(UNarrativeUITestWidget*)> OnConfirm;
	int32 Starts = 0;
	int32 Confirms = 0;
	UPROPERTY(Transient)
	TObjectPtr<UWidgetAnimation> Animation;
};

UCLASS(Hidden)
class UNarrativeManagedDialogueTestWidget : public UWidgetBase, public IDialogueWidgetInterface
{
	GENERATED_BODY()
protected:
	virtual void NativeOnInitialized() override;
public:
	virtual void InitializeDialogueWidget_Implementation(UNarrativeSystemComponent* InComponent) override;
	virtual void PresentDialogueLine_Implementation(const FText& Name, const FDialogueLine& Line, FGameplayTag Tag) override;
	virtual void PresentDialogueOptions_Implementation(const TArray<FNarrativeOptionView>& InOptions, FGameplayTag Tag) override;
	virtual void ClearDialogueLine_Implementation() override;
	virtual void EndDialoguePresentation_Implementation(ENarrativeEndReason Reason, const FString& Diagnostic) override;
public:
	UPROPERTY()
	TObjectPtr<UNarrativeSystemComponent> Component;
	FText Speaker;
	FDialogueLine CurrentLine;
	TArray<FNarrativeOptionView> Options;
	int32 Initializations = 0;
	int32 Lines = 0;
	int32 Clears = 0;
	int32 Ends = 0;
	bool bWasRefresh = false;
	int64 Token = 0;
	ENarrativeEndReason LastReason = ENarrativeEndReason::Completed;
	TWeakObjectPtr<UNarrativeManagedDialogueTestWidget> LastCreated;
	TFunction<void(UNarrativeManagedDialogueTestWidget*)> OnBirth;
	TFunction<void(UNarrativeManagedDialogueTestWidget*)> OnInitialize;
	TFunction<void(UNarrativeManagedDialogueTestWidget*)> OnLine;
	TFunction<void(UNarrativeManagedDialogueTestWidget*)> OnEnd;
};

UCLASS(Hidden)
class UNarrativeSpecialDialogueTestWidget : public UNarrativeManagedDialogueTestWidget
{
	GENERATED_BODY()
};

UCLASS(Hidden)
class UNarrativePassiveDialogueTestWidget : public UDialogueWidgetInterfaceTestWidget
{
	GENERATED_BODY()
protected:
	virtual void NativeOnInitialized() override;
};
