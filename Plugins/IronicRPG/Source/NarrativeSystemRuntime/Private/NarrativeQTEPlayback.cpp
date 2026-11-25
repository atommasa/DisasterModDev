// Copyright Ironic Studio. All Rights Reserved.
#include "NarrativeSystemComponent.h"
#include "NarrativeQTERequest.h"
#include "Narrative/NarrativeQTEWidget.h"
#include "Narrative/NarrativeCameraDirector.h"
#include "Narrative/Dialogue.h"
#include "NarrativeRuntimeGraph.h"
#include "Nodes/NarrativeQTENodeInfo.h"
#include "UObject/StrongObjectPtr.h"

FNarrativeQTEView UNarrativeSystemComponent::GetQTEView() const { return ActiveQTE ? ActiveQTE->GetView() : FNarrativeQTEView(); }

TSubclassOf<UWidgetBase> UNarrativeSystemComponent::ResolveQTEWidgetClass(FGameplayTag Tag) const
{
	if (const auto* Class = QTEWidgetClassOverrides.Find(Tag); Class && *Class && !Class->Get()->HasAnyClassFlags(CLASS_Abstract)) { return *Class; }
	return DefaultQTEWidgetClass ? DefaultQTEWidgetClass.Get() : UNarrativeQTEWidget::StaticClass();
}

void UNarrativeSystemComponent::StartQTE(const UNarrativeQTENodeInfo* Info)
{
	FString Diagnostic;
	if (GetInteractionMode() != EDialogueInteractionMode::Focused || !Info->ValidateQTE(Diagnostic))
	{
		Finish(ENarrativeEndReason::Failed, Diagnostic.IsEmpty() ? TEXT("QTE requires an explicit Focused interaction mode.") : Diagnostic);
		return;
	}
	const uint64 Request = Generation;
	ClearLinePresentation();
	CurrentOptions.Reset();
	CurrentLine = {};
	if (Generation != Request) { return; }
	ReleaseDialogueWidget(ENarrativeEndReason::Cancelled, TEXT("QTE is taking over presentation."));
	if (Generation != Request) { return; }
	if (CameraDirector) { CameraDirector->ApplyShot(Info->CameraShot); }
	if (Generation != Request) { return; }
	State = ENarrativePlaybackState::WaitingForQTE;
	TStrongObjectPtr<UNarrativeQTERequest> Prepared(NewObject<UNarrativeQTERequest>(this));
	ActiveQTE = Prepared.Get();
	if (!Prepared->Start(this, Info, ResolveQTEWidgetClass(Info->PresentationTag), QTEInputSettings, QTEWidgetLayer, Diagnostic))
	{
		if (Generation == Request && ActiveQTE == Prepared.Get())
		{ HandleQTEResolved(Prepared.Get(), ENarrativeQTEResult::Error, Diagnostic); }
	}
}

void UNarrativeSystemComponent::NotifyQTEReady(UNarrativeQTERequest* Request)
{
	FScopedDialogueOperation Operation(*this);
	if (ActiveQTE != Request || !Request->HasIdentity() || bFinishing || bEndingPlay) { return; }
	const auto View = Request->GetView();
	TGuardValue<bool> Guard(bPumping, true);
	OnQTEPresented.Broadcast(View);
}

void UNarrativeSystemComponent::ReleaseQTE(bool bNotifyCancelled)
{
	TStrongObjectPtr<UNarrativeQTERequest> Request(ActiveQTE);
	ActiveQTE = nullptr;
	if (!Request) { return; }
	Request->Stop();
	if (bNotifyCancelled) { OnQTEEnded.Broadcast(Request->ID, ENarrativeQTEResult::Cancelled); }
}

void UNarrativeSystemComponent::HandleQTEResolved(UNarrativeQTERequest* Request, ENarrativeQTEResult Result, const FString& Diagnostic)
{
	FScopedDialogueOperation Operation(*this);
	if (ActiveQTE != Request || State != ENarrativePlaybackState::WaitingForQTE || bFinishing || bEndingPlay) { return; }
	TStrongObjectPtr<UNarrativeSystemComponent> Self(this);
	TStrongObjectPtr<UNarrativeRuntimeGraph> Graph(ActiveGraph);
	TStrongObjectPtr<UDialogue> Session(ActiveDialogue);
	const uint64 Expected = Generation;
	const FGuid ID = Request->ID;
	const bool bWasPumping = bPumping;
	{
		TGuardValue<bool> Guard(bPumping, true);
		ReleaseQTE(false);
		if (Expected != Generation || State != ENarrativePlaybackState::WaitingForQTE)
		{
			OnQTEEnded.Broadcast(ID, ENarrativeQTEResult::Cancelled);
			return;
		}
		OnQTEEnded.Broadcast(ID, Result);
		if (Expected != Generation || State != ENarrativePlaybackState::WaitingForQTE) { return; }
		if (Result == ENarrativeQTEResult::Cancelled) { Finish(ENarrativeEndReason::Cancelled, Diagnostic); return; }
		if (Result == ENarrativeQTEResult::Error) { Finish(ENarrativeEndReason::Failed, Diagnostic); return; }
		FNarrativeNodeEventData Event;
  Event.QTEResult = Result;
  if (!NotifyNodeEvent(CurrentNode->NodeInfo, Event)) { return; }
  State = ENarrativePlaybackState::Executing;
  FollowOutput(Result == ENarrativeQTEResult::Success ? 0 : 1);
	}
	if (!bWasPumping) { Pump(); }
}
