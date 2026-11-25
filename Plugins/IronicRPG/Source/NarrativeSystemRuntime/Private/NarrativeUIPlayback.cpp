// Copyright Ironic Studio. All Rights Reserved.
#include "NarrativeSystemComponent.h"
#include "NarrativeUIRequest.h"
#include "Nodes/NarrativeShowUINodeInfo.h"
#include "NarrativeRuntimeGraph.h"
#include "Narrative/Dialogue.h"
#include "UObject/StrongObjectPtr.h"

void UNarrativeSystemComponent::StartUI(const UNarrativeShowUINodeInfo* Info)
{
	const uint64 Expected = Generation;
	ClearLinePresentation();
	if (Generation != Expected) { return; }
	ReleaseDialogueWidget(ENarrativeEndReason::Cancelled, TEXT("Show UI is taking over presentation."));
	if (Generation != Expected) { return; }
	CurrentOptions.Reset();
	CurrentLine = {};
	State = ENarrativePlaybackState::WaitingForUI;
	TStrongObjectPtr<UNarrativeUIRequest> Request(NewObject<UNarrativeUIRequest>(this));
	ActiveUI = Request.Get();
	FString Diagnostic;
	if (!Request->Start(this, Info, Diagnostic) && Generation == Expected && ActiveUI == Request.Get())
	{ HandleUIResolved(Request.Get(), ENarrativeUIResult::Failed, Diagnostic); }
}

void UNarrativeSystemComponent::ReleaseUI(ENarrativeUIResult Result, bool bNotify)
{
	TStrongObjectPtr<UNarrativeUIRequest> Request(ActiveUI);
	ActiveUI = nullptr;
	if (!Request) { return; }
	TStrongObjectPtr<UNarrativeNodeInfo> Info(Request->Node.IsValid() ? Request->Node->NodeInfo : nullptr);
	Request->Stop();
	if (bNotify && !bEndingPlay && Info && ActiveDialogue)
	{
		FNarrativeNodeEventData Event;
		Event.UIResult = Result;
		NotifyNodeEvent(Info.Get(), Event);
	}
}

void UNarrativeSystemComponent::HandleUIResolved(UNarrativeUIRequest* Request, ENarrativeUIResult Result, const FString& Diagnostic)
{
	FScopedDialogueOperation Operation(*this);
	if (ActiveUI != Request || State != ENarrativePlaybackState::WaitingForUI || bFinishing || bEndingPlay) { return; }
	TStrongObjectPtr<UNarrativeSystemComponent> Self(this);
	TStrongObjectPtr<UNarrativeRuntimeGraph> Graph(ActiveGraph);
	TStrongObjectPtr<UDialogue> Session(ActiveDialogue);
	const uint64 Expected = Generation;
	const bool bWasPumping = bPumping;
	{
		TGuardValue<bool> Guard(bPumping, true);
		ReleaseUI(Result);
		if (Expected != Generation || State != ENarrativePlaybackState::WaitingForUI) { return; }
		if (Result != ENarrativeUIResult::Completed)
		{ Finish(Result == ENarrativeUIResult::Failed ? ENarrativeEndReason::Failed : ENarrativeEndReason::Cancelled, Diagnostic); return; }
		State = ENarrativePlaybackState::Executing;
		FollowOutput(0);
	}
	if (!bWasPumping) { Pump(); }
}
