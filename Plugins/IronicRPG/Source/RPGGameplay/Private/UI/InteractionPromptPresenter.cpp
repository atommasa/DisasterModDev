// Copyright Ironic Studio. All Rights Reserved.

#include "UI/InteractionPromptPresenter.h"

#include "Blueprint/WidgetTree.h"
#include "Components/InteractionControlComponent.h"
#include "Components/SizeBox.h"
#include "GameFramework/PlayerController.h"
#include "UI/InteractionPromptWidget.h"

TSharedRef<SWidget> UInteractionPromptPresenter::RebuildWidget()
{
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		WidgetTree->RootWidget = WidgetTree->ConstructWidget<USizeBox>();
	}
	return Super::RebuildWidget();
}

void UInteractionPromptPresenter::NativeConstruct()
{
	Super::NativeConstruct();
	SetVisibility(ESlateVisibility::HitTestInvisible);

	APlayerController* PlayerController = GetOwningPlayer();
	if (PlayerController && PlayerController->IsLocalController())
	{
		InteractionControl = PlayerController->FindComponentByClass<UInteractionControlComponent>();
	}
	if (UInteractionControlComponent* Control = InteractionControl.Get())
	{
		Control->OnInteractionViewChanged.AddUniqueDynamic(this, &UInteractionPromptPresenter::HandleInteractionViewChanged);
		HandleInteractionViewChanged(Control->GetInteractionView());
	}
}

void UInteractionPromptPresenter::NativeDestruct()
{
	if (UInteractionControlComponent* Control = InteractionControl.Get())
	{
		Control->OnInteractionViewChanged.RemoveDynamic(this, &UInteractionPromptPresenter::HandleInteractionViewChanged);
	}
	InteractionControl.Reset();
	if (USizeBox* PromptHost = Cast<USizeBox>(GetRootWidget()))
	{
		PromptHost->ClearChildren();
	}
	Super::NativeDestruct();
}

void UInteractionPromptPresenter::HandleInteractionViewChanged(const FInteractionViewSnapshot& Snapshot)
{
	USizeBox* PromptHost = Cast<USizeBox>(GetRootWidget());
	if (!PromptHost)
	{
		return;
	}
	if (!Snapshot.bHasFocusedInteraction || Snapshot.FocusedInteraction.ActivationState == EInteractionActivationState::Pending)
	{
		PromptHost->ClearChildren();
		return;
	}

	const int32 Revision = Snapshot.Revision;
	const FInteractionFocusView View = Snapshot.FocusedInteraction;
	TSubclassOf<UInteractionPromptWidget> WidgetClass = View.PromptWidgetClass.Get();
	if (!WidgetClass || WidgetClass->HasAnyClassFlags(CLASS_Abstract))
	{
		WidgetClass = UInteractionPromptWidget::StaticClass();
	}
	if (UInteractionPromptWidget* Current = Cast<UInteractionPromptWidget>(PromptHost->GetContent()); Current && Current->GetClass() == WidgetClass)
	{
		Current->SetPromptView(View);
		return;
	}

	PromptHost->ClearChildren();
	if (!InteractionControl.IsValid() || InteractionControl->GetInteractionView().Revision != Revision)
	{
		return;
	}
	UInteractionPromptWidget* Prompt = CreateWidget<UInteractionPromptWidget>(GetOwningPlayer(), WidgetClass);
	if (Prompt && InteractionControl.IsValid() && InteractionControl->GetInteractionView().Revision == Revision)
	{
		Prompt->SetPromptView(View);
		PromptHost->AddChild(Prompt);
	}
}
