// Copyright Ironic Studio. All Rights Reserved.
#include "NarrativeQTERequest.h"
#include "NarrativeSystemComponent.h"
#include "NarrativeRuntimeGraph.h"
#include "Nodes/NarrativeQTENodeInfo.h"
#include "Characters/Components/CharacterAbilitySystemComponent.h"
#include "Components/UIControlComponent.h"
#include "Widgets/WidgetBase.h"
#include "RPGRootUILayout.h"
#include "GameFramework/PlayerController.h"
#include "Controllers/RPGPlayerController.h"
#include "GameFramework/Pawn.h"
#include "Engine/World.h"
#include "UObject/StrongObjectPtr.h"
#include "LevelSequencePlayer.h"
#include "LevelSequence.h"

UWorld* UNarrativeQTERequest::GetWorld() const { return Component.IsValid() ? Component->GetWorld() : nullptr; }

bool UNarrativeQTERequest::Start(UNarrativeSystemComponent* Owner, const UNarrativeQTENodeInfo* Info, TSubclassOf<UWidgetBase> WidgetClass,
	const FTaggedInputCaptureSettings& InputSettings, ERPGUILayer Layer, FString& Diagnostic)
{
	Component = Owner;
	OwnerNode = Owner->CurrentNode;
	OwnerGeneration = Owner->Generation;
	ID = FGuid::NewGuid();
	UILayer = Layer;
	View.RequestID = ID;
	View.RequiredInputTag = Info->RequiredInputTag;
	View.PresentationTag = Info->PresentationTag;
	View.TimeLimit = View.RemainingTime = Info->TimeLimit;
 WindowMode = View.WindowMode = Info->WindowMode;
 View.bHasDeadline = WindowMode != ENarrativeQTEWindowMode::UntilResolved;
 if (!View.bHasDeadline) { View.TimeLimit = View.RemainingTime = 0; }
	WrongInputPolicy = Info->WrongInputPolicy;
	if (!Challenge.Configure(Info->Input, Info->RequiredInputTag, Diagnostic)) { return false; }
	if (!InputSettings.Validate(Diagnostic)) { return false; }
	if (!InputSettings.Bindings.ContainsByPredicate([Info](const auto& Item) { return Item.InputTag == Info->RequiredInputTag; }))
	{ Diagnostic = TEXT("QTE Required Input Tag is missing from the component's QTE Input Settings."); return false; }
	auto* PC = Cast<APlayerController>(Owner->GetOwner());
	Pawn = PC ? PC->GetPawn() : nullptr;
	ASC = Pawn.IsValid() ? Pawn->FindComponentByClass<URPGAbilitySystemComponent>() : nullptr;
	UI = Owner->DialogueUIControl;
	if (!PC || !PC->IsLocalController() || !ASC.IsValid() || !UI.IsValid() || !WidgetClass ||
		WidgetClass->HasAnyClassFlags(CLASS_Abstract) || !GetWorld() || !ASC->AbilityActorInfo.IsValid() ||
		ASC->AbilityActorInfo->AvatarActor.Get() != Pawn.Get())
	{ Diagnostic = TEXT("QTE requires Focused UI control, a local player Pawn with an initialized RPG ASC, and a concrete WidgetBase."); return false; }
	ASCGeneration = ASC->GetActorInfoGeneration();
	bLive = true;
 if (WindowMode == ENarrativeQTEWindowMode::SequenceMarks && !BindSequenceWindow(Info, Diagnostic)) { return false; }
 if (WindowMode == ENarrativeQTEWindowMode::UntilResolved && Owner->SequencePlayer && !BindSequenceSource(Diagnostic)) { return false; }
 LastWorldTime = GetWorld()->GetTimeSeconds();
	TStrongObjectPtr<UWidgetBase> Prepared(UI->PushWidget(Layer, WidgetClass, FRPGUIOpenArgs(), true));
	if (!HasIdentity())
	{
		if (Prepared && UI.IsValid()) { UI->RemoveWidget(Layer, Prepared.Get()); }
		Diagnostic = TEXT("QTE was cancelled while constructing its page."); return false;
	}
	Page = Prepared.Get();
	if (!Page) { Diagnostic = TEXT("QTE page could not be created. Configure UIControlComponent RootLayout and its stacks."); return false; }
	Page->SetIsFocusable(true);
	Page->SetUserFocus(PC);
	if (!HasIdentity()) { Diagnostic = TEXT("QTE was cancelled while focusing its page."); return false; }
	InputListener = ASC->RegisterInputEventListener(this, FTaggedInputEventListener::CreateUObject(this, &UNarrativeQTERequest::Input), 1000);
	CaptureHandle = UI->AcquireTaggedInputCapture(this, Page, InputSettings,
		FOnCapturedInputEvent::CreateUObject(this, &UNarrativeQTERequest::Capture), Diagnostic);
	if (!CaptureHandle.IsValid() || !HasIdentity()) { return false; }
	View.InputKeys = UI->GetCapturedInputKeys(CaptureHandle, View.RequiredInputTag);
	Ticker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &UNarrativeQTERequest::Tick));
	return true;
}

bool UNarrativeQTERequest::HasIdentity() const
{
	const auto* Owner = Component.Get();
	const auto* PC = Owner ? Cast<ARPGPlayerController>(Owner->GetOwner()) : nullptr;
	return bLive && Owner && Owner->ActiveQTE == this && Owner->CurrentNode == OwnerNode.Get() && Owner->Generation == OwnerGeneration &&
		Owner->State == ENarrativePlaybackState::WaitingForQTE && PC && Pawn.IsValid() && PC->GetPawn() == Pawn.Get() &&
		ASC.IsValid() && Pawn->FindComponentByClass<URPGAbilitySystemComponent>() == ASC.Get() &&
		ASC->GetActorInfoGeneration() == ASCGeneration && PC->GetControlMode() == ERPGControlMode::UI;
}

FNarrativeQTEView UNarrativeQTERequest::GetView() const
{
	auto Result = View;
	Result.bReady = bReady;
 auto Preview = Challenge;
 if (!IsChallengeActive()) { Preview.Suspend(); }
 else if (!bPending) { AdvanceChallenge(Preview, GetInputClock()); }
 Result.InputProgress = Preview.GetProgress();
	const bool bUIActive = UI.IsValid() && UI->IsTaggedInputCaptureActive(CaptureHandle);
 Result.bSuspended = !bUIActive || (bSequenceBound && !IsSequenceInputActive());
 if (WindowMode == ENarrativeQTEWindowMode::SequenceMarks)
 {
  const FFrameTime Time = GetSequenceTime();
  Result.RemainingTime = bDeadlineReached ? 0 : FMath::Clamp(float((WindowEnd - Time.AsDecimal()) / SequenceRate.AsDecimal()),
   0.f, Result.TimeLimit);
  Result.ElapsedTime = Result.TimeLimit - Result.RemainingTime;
  Result.bWindowOpen = bReady && !bPending && !Result.bSuspended && Time >= FFrameTime(WindowStart) && Time < FFrameTime(WindowEnd);
  return Result;
 }
 Result.bWindowOpen = bReady && !bPending && !Result.bSuspended;
 Result.ElapsedTime = float(GetInputClock());
 Result.RemainingTime = View.bHasDeadline ? FMath::Max(0.f, Result.TimeLimit - Result.ElapsedTime) : 0;
	return Result;
}

void UNarrativeQTERequest::Capture(const FTaggedInputEvent& Event)
{
	TStrongObjectPtr<UNarrativeQTERequest> Self(this);
	if (!ASC.IsValid() || !CaptureHandle.IsValid() || Event.SourceID != CaptureHandle) { return; }
	if (Event.Phase == ETaggedInputPhase::Pressed && (!HasIdentity() || !bReady || bPending)) { return; }
	TGuardValue<bool> Guard(bRoutingCapture, true);
	ASC->RouteInputEvent(Event);
}

double UNarrativeQTERequest::GetInputClock() const
{
 if (WindowMode == ENarrativeQTEWindowMode::SequenceMarks) { return GetSequenceTime().AsDecimal() / SequenceRate.AsDecimal(); }
 double SinceTick = 0;
 if (bReady && bWasActive && IsChallengeActive() && GetWorld())
 { SinceTick = FMath::Max(0.0, GetWorld()->GetTimeSeconds() - LastWorldTime); }
 return Elapsed + SinceTick;
}

bool UNarrativeQTERequest::IsChallengeActive(bool bNaturalEnd) const
{
 if (!bReady || !UI.IsValid() || !UI->IsTaggedInputCaptureActive(CaptureHandle)) { return false; }
 if (WindowMode == ENarrativeQTEWindowMode::SequenceMarks)
 { return (IsSequenceInputActive() || bNaturalEnd) && GetSequenceTime() >= FFrameTime(WindowStart); }
 return !bSequenceBound || IsSequenceInputActive();
}

double UNarrativeQTERequest::GetDeadlineClock() const
{
 return WindowMode == ENarrativeQTEWindowMode::SequenceMarks ? WindowEnd / SequenceRate.AsDecimal() : View.TimeLimit;
}

bool UNarrativeQTERequest::AdvanceChallenge(FTaggedInputChallenge& Sample, double Clock) const
{
 const double End = GetDeadlineClock();
 if (!bWindowActivated)
 {
  if (View.bHasDeadline && Clock >= End) { return false; }
  Sample.Advance(0); // Evaluate an initial Mash threshold only after this window actually opens.
 }
 else if (bInputWasActive)
 {
  const double Available = FMath::Max(0.0, (View.bHasDeadline ? FMath::Min(Clock, End) : Clock) - LastInputClock);
  const bool bHoldAtDeadline = Sample.GetProgress().InputMode == ETaggedInputChallengeMode::Hold && View.bHasDeadline &&
   Clock >= End && Sample.GetRemainingHoldTime() >= Available - 1.e-8;
  // Hold preserves its exclusive completion deadline. Mash applies decay through the endpoint before final settlement.
  if (!bHoldAtDeadline) { Sample.Advance(Available); }
 }
 return true;
}

void UNarrativeQTERequest::ResolveChallengeResult()
{
 if (Challenge.GetResult() == ETaggedInputChallengeResult::Success) { ResolveLater(ENarrativeQTEResult::Success); }
 else if (Challenge.GetResult() == ETaggedInputChallengeResult::Depleted) { ResolveLater(ENarrativeQTEResult::Depleted); }
}

void UNarrativeQTERequest::ResolveDeadline()
{
 if (bPending) { return; }
 if (bWindowActivated)
 {
  Challenge.Finish();
  ResolveChallengeResult();
 }
 if (!bPending) { ResolveLater(ENarrativeQTEResult::Timeout); }
}

void UNarrativeQTERequest::SampleChallenge(double Clock, bool bNaturalEnd)
{
 const bool bActive = IsChallengeActive(bNaturalEnd);
 if (!bActive) { Challenge.Suspend(); }
 else if (!bPending)
 {
  bWindowActivated = AdvanceChallenge(Challenge, Clock);
  if (bWindowActivated) { ResolveChallengeResult(); }
 }
 LastInputClock = Clock;
 bInputWasActive = bActive;
}

EInputRouteResult UNarrativeQTERequest::Input(const FTaggedInputEvent& Event)
{
 TStrongObjectPtr<UNarrativeQTERequest> Self(this);
 if (!bLive) { return EInputRouteResult::PassThrough; }
 if (Event.SourceID != CaptureHandle) { return EInputRouteResult::Blocked; }
 if (!HasIdentity()) { ResolveLater(ENarrativeQTEResult::Cancelled); return EInputRouteResult::Blocked; }
 if (bSequenceBound && !HasSequenceIdentity())
 { ResolveLater(ENarrativeQTEResult::Cancelled); return EInputRouteResult::Blocked; }
 if (WindowMode == ENarrativeQTEWindowMode::SequenceMarks)
 {
  ObserveSequenceTime(GetSequenceTime());
 }
 SampleChallenge(GetInputClock());
 // Paired terminals must clear held state even while a modal or focus loss has suspended input.
 if (Event.Phase != ETaggedInputPhase::Pressed)
 {
  Challenge.HandleEvent(Event);
  return EInputRouteResult::Blocked;
 }
 if (!bReady || bPending || !bRoutingCapture || !IsChallengeActive()) { return EInputRouteResult::Blocked; }
 if (View.bHasDeadline && GetInputClock() >= GetDeadlineClock()) { ResolveDeadline(); return EInputRouteResult::Consumed; }
 if (Event.InputTag == View.RequiredInputTag)
 {
  Challenge.HandleEvent(Event); ResolveChallengeResult();
  return EInputRouteResult::Consumed;
 }
 if (WrongInputPolicy == ENarrativeQTEWrongInputPolicy::Fail)
 { ResolveLater(ENarrativeQTEResult::WrongInput); return EInputRouteResult::Consumed; }
 return EInputRouteResult::Blocked;
}

void UNarrativeQTERequest::ResolveLater(ENarrativeQTEResult Result, const FString& Diagnostic)
{
	if (!bLive || bPending) { return; }
	bPending = true;
	PendingResult = Result;
	PendingDiagnostic = Diagnostic;
}

bool UNarrativeQTERequest::Tick(float)
{
	TStrongObjectPtr<UNarrativeQTERequest> Self(this);
	if (!bLive) { return false; }
	if (!HasIdentity() || !UI.IsValid() || !UI->GetRootLayout() || !UI->GetRootLayout()->IsInViewport() ||
		!Page || !Page->GetParent() || !UI->IsTaggedInputCaptureValid(CaptureHandle) ||
  (bSequenceBound && !HasSequenceIdentity()))
	{
		// External ownership loss wins even when an input was queued earlier in this frame.
		bPending = true;
		PendingResult = ENarrativeQTEResult::Cancelled;
		PendingDiagnostic = TEXT("QTE player, ASC, page or input capture was replaced.");
	}
 if (!bPending && WindowMode == ENarrativeQTEWindowMode::SequenceMarks)
 {
  ObserveSequenceTime(GetSequenceTime());
 }
 if (!bPending && bSequenceBound) { UpdateSequencePause(); }
 if (bPending)
 {
  if (auto* Owner = Component.Get()) { Owner->HandleQTEResolved(this, PendingResult, PendingDiagnostic); }
		return false;
	}
	const bool bTop = UI->GetTopInteractiveWidget() == Page;
	if (bTop && !bWasTop)
	{
		if (auto* PC = Cast<APlayerController>(Component->GetOwner())) { Page->SetUserFocus(PC); }
		if (!bLive) { return false; }
	}
	bWasTop = bTop;
	const double Now = GetWorld()->GetTimeSeconds();
	const bool bCaptureActive = UI->IsTaggedInputCaptureActive(CaptureHandle);
 const bool bActive = bCaptureActive && (!bSequenceBound || IsSequenceInputActive());
	if (!bReady && bTop && !GetWorld()->IsPaused() &&
  (!bSequenceBound || IsSequenceInputActive()))
 { PreparationElapsed += FMath::Max(0.0, Now - LastWorldTime); }
	if (WindowMode != ENarrativeQTEWindowMode::SequenceMarks && bActive && bWasActive && bReady) { Elapsed += FMath::Max(0.0, Now - LastWorldTime); }
	LastWorldTime = Now;
	bWasActive = bActive;
	if (!bReady && bCaptureActive)
	{
		bReady = true;
		Component->NotifyQTEReady(this);
		if (!bLive) { return false; }
  if (bSequenceBound) { UpdateSequencePause(); }
	}
	SampleChallenge(GetInputClock());
	if (WindowMode == ENarrativeQTEWindowMode::TimeLimit && bReady && Elapsed >= View.TimeLimit) { ResolveDeadline(); }
	if (!bReady && PreparationElapsed >= 5.0)
	{ ResolveLater(ENarrativeQTEResult::Error, TEXT("QTE page did not become visible within five seconds of active UI time.")); }
	return bLive;
}

void UNarrativeQTERequest::Stop()
{
	bLive = false;
 Challenge.Suspend();
 TStrongObjectPtr<ULevelSequencePlayer> Player(Sequence.Get());
 if (Player) { Player->OnSequenceUpdated().Remove(SequenceUpdateHandle); }
 SequenceUpdateHandle.Reset();
 const bool bResume = bOwnsSequencePause;
 bOwnsSequencePause = false;
 FTSTicker::RemoveTicker(Ticker);
	Ticker.Reset();
	if (ASC.IsValid()) { ASC->UnregisterInputEventListener(InputListener); }
	InputListener.Reset();
	if (UI.IsValid())
	{
		UI->ReleaseTaggedInputCapture(CaptureHandle);
		if (Page) { UI->RemoveWidget(UILayer, Page); }
	}
	if (ASC.IsValid()) { ASC->CancelInputEvents(CaptureHandle); }
	CaptureHandle.Invalidate();
	Page = nullptr;
 auto* Owner = Component.Get();
 if (bResume && Player && Owner && Owner->SequencePlayer == Player.Get() && Owner->SequenceRequest == SequenceRequest &&
  Owner->Generation == OwnerGeneration && Owner->IsDialogueActive() && !Owner->bFinishing && !Owner->bEndingPlay && Player->IsPaused())
 { ResumeSequencePlayback(); }
 Sequence.Reset();
}

void UNarrativeQTERequest::BeginDestroy() { Stop(); Super::BeginDestroy(); }


bool UNarrativeQTERequest::BindSequenceSource(FString& Diagnostic)
{
 auto* Owner = Component.Get();
 Sequence = Owner->SequencePlayer;
 SequenceAsset = Sequence.IsValid() ? Cast<ULevelSequence>(Sequence->GetSequence()) : nullptr;
 SequenceRate = Sequence.IsValid() ? Sequence->GetFrameRate() : FFrameRate();
 SequenceRequest = Owner->SequenceRequest;
 bSequenceBound = true;
 if (!Owner->bSequenceGraphYielded || !HasSequenceIdentity())
 { Diagnostic = TEXT("QTE requires a valid retained PlaySequence instance that has handed control to the Graph."); return false; }
 return true;
}

bool UNarrativeQTERequest::BindSequenceWindow(const UNarrativeQTENodeInfo* Info, FString& Diagnostic)
{
 FDialogueSequenceMarkPlan Plan;
 if (!Info->ResolveSequenceWindow(Plan, WindowStart, WindowEnd, Diagnostic) || !BindSequenceSource(Diagnostic)) { return false; }
 if (SequenceAsset.Get() != Info->SequenceAsset || SequenceRate != Plan.Rate)
 { Diagnostic = TEXT("Sequence Mark QTE requires the matching retained PlaySequence asset and frame rate."); return false; }
 View.TimeLimit = View.RemainingTime = float((double(WindowEnd) - WindowStart) / SequenceRate.AsDecimal());
 LastSequenceTime = GetSequenceTime();
 SequenceUpdateHandle = Sequence->OnSequenceUpdated().AddUObject(this, &UNarrativeQTERequest::SequenceUpdated);
 ObserveSequenceTime(LastSequenceTime);
 return true;
}

bool UNarrativeQTERequest::HasSequenceIdentity() const
{
 if (bSequenceRetiredAtEnd) { return true; }
 const auto* Owner = Component.Get();
 return Owner && Sequence.IsValid() && SequenceAsset.IsValid() && Owner->SequencePlayer == Sequence.Get() &&
  Owner->SequenceRequest == SequenceRequest && Sequence->GetSequence() == SequenceAsset.Get() && Sequence->GetFrameRate() == SequenceRate &&
  Sequence->GetPlayRate() > 0 && !Sequence->IsReversed() && (Sequence->IsPlaying() || Sequence->IsPaused());
}

bool UNarrativeQTERequest::IsSequenceInputActive() const
{
 if (bSequenceRetiredAtEnd || !HasSequenceIdentity()) { return false; }
 if (Sequence->IsPlaying()) { return true; }
 // Native Mark routing pauses at its target while the queued continuation finishes evaluation.
 // This is continuous QTE time, not an external pause or a reason to release a held input.
 const auto* Owner = Component.Get();
 return WindowMode == ENarrativeQTEWindowMode::UntilResolved && Sequence->IsPaused() && Owner &&
  Owner->SequenceMarkPlan.Marks.IsValidIndex(Owner->SequencePendingMark) &&
  Sequence->GetCurrentTime().Time >= FFrameTime(Owner->SequenceMarkPlan.Marks[Owner->SequencePendingMark].Frame);
}

FFrameTime UNarrativeQTERequest::GetSequenceTime() const
{
 if (bSequenceRetiredAtEnd || !Sequence.IsValid()) { return FFrameTime(WindowEnd); }
 const auto Time = Sequence->GetCurrentTime();
 return FFrameRate::TransformTime(Time.Time, Time.Rate, SequenceRate);
}

void UNarrativeQTERequest::ObserveSequenceTime(FFrameTime Time)
{
 if (!bLive || bDeadlineReached) { return; }
 if (Time < LastSequenceTime)
 {
  bPending = true;
  PendingResult = ENarrativeQTEResult::Cancelled;
  PendingDiagnostic = TEXT("Sequence moved backwards during a QTE window.");
 }
 else
 {
  SampleChallenge(Time.AsDecimal() / SequenceRate.AsDecimal(), bSequenceRetiredAtEnd);
  if (Time >= FFrameTime(WindowEnd))
  {
   bDeadlineReached = true;
   ResolveDeadline();
  }
 }
 LastSequenceTime = Time;
}

void UNarrativeQTERequest::SequenceUpdated(const UMovieSceneSequencePlayer& Source, FFrameTime CurrentTime, FFrameTime)
{
 if (&Source != Sequence.Get() || !bLive || !HasSequenceIdentity()) { return; }
 ObserveSequenceTime(FFrameRate::TransformTime(CurrentTime, Source.GetFrameRate(), SequenceRate));
}

void UNarrativeQTERequest::SequenceRetiring(ULevelSequencePlayer* Source, ENarrativeSequenceEventType Result)
{
 if (!bSequenceBound || !bLive || Source != Sequence.Get()) { return; }
 const auto* Owner = Component.Get();
 const bool bSameSource = Owner && Owner->SequenceRequest == SequenceRequest && Source->GetSequence() == SequenceAsset.Get() &&
  Source->GetFrameRate() == SequenceRate && Source->GetPlayRate() > 0 && !Source->IsReversed();
 if (WindowMode == ENarrativeQTEWindowMode::SequenceMarks && bSameSource && Result == ENarrativeSequenceEventType::Completed &&
  FFrameRate::TransformTime(Source->GetEndTime().Time, Source->GetEndTime().Rate, SequenceRate) >= FFrameTime(WindowEnd))
 {
  // Natural playback may finish on the last evaluated frame before an exclusive upper playback bound.
  bSequenceRetiredAtEnd = true;
  ObserveSequenceTime(FFrameTime(WindowEnd));
 }
 else
 {
  bSequenceRetiredAtEnd = false;
  bPending = true;
  PendingResult = ENarrativeQTEResult::Cancelled;
  PendingDiagnostic = TEXT("The QTE's Sequence instance ended, stopped or was replaced.");
 }
}

void UNarrativeQTERequest::UpdateSequencePause()
{
 if (!bReady || !Sequence.IsValid() || bSequenceRetiredAtEnd) { return; }
 const bool bUIActive = UI.IsValid() && UI->IsTaggedInputCaptureActive(CaptureHandle);
 if (!bUIActive && Sequence->IsPlaying())
 {
  bOwnsSequencePause = true;
  Sequence->Pause();
 }
 else if (bUIActive && bOwnsSequencePause)
 {
  bOwnsSequencePause = false;
  if (Sequence->IsPaused()) { ResumeSequencePlayback(); }
 }
}


void UNarrativeQTERequest::ResumeSequencePlayback()
{
 auto* Owner = Component.Get();
 if (!Sequence.IsValid() || !Owner || Owner->SequencePlayer != Sequence.Get() || Owner->SequenceRequest != SequenceRequest) { return; }
 const int32 Index = Owner->SequencePendingMark;
 if (Owner->SequenceMarkPlan.Marks.IsValidIndex(Index))
 {
  if (Sequence->GetCurrentTime().Time >= FFrameTime(Owner->SequenceMarkPlan.Marks[Index].Frame))
  { Owner->QueueSequenceTransition(SequenceRequest, Sequence.Get()); return; }
  FMovieSceneSequencePlayToParams Params;
  Sequence->PlayTo(FMovieSceneSequencePlaybackParams(FFrameTime(Owner->SequenceMarkPlan.Marks[Index].Frame),
   EUpdatePositionMethod::Play), Params);
 }
 else if (Sequence->GetCurrentTime().Time < Sequence->GetEndTime().Time) { Sequence->Play(); }
}
