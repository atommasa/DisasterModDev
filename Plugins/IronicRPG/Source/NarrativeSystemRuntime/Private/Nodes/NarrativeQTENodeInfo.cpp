// Copyright Ironic Studio. All Rights Reserved.
#include "Nodes/NarrativeQTENodeInfo.h"

bool UNarrativeQTENodeInfo::ValidateQTE(FString& Diagnostic) const
{
 if (!Input.Validate(Diagnostic)) { return false; }
 if (WindowMode == ENarrativeQTEWindowMode::UntilResolved && Input.InputMode == ETaggedInputChallengeMode::Mash &&
  !Input.Mash.bSucceedOnThreshold)
 { Diagnostic = TEXT("Until Resolved Mash requires Succeed On Threshold; it has no deadline or external settlement."); return false; }
	if (!RequiredInputTag.IsValid() || (WindowMode == ENarrativeQTEWindowMode::TimeLimit && (!FMath::IsFinite(TimeLimit) || TimeLimit <= 0)))
	{ Diagnostic = TEXT("QTE requires an input tag and a finite, positive time limit."); return false; }
	if (CameraShot.Mode == EDialogueCameraMode::Actor && CameraShot.Target == EDialogueCameraTarget::CurrentSpeaker)
	{ Diagnostic = TEXT("QTE actor shots require Player or an explicit Speaker target."); return false; }
 if (WindowMode == ENarrativeQTEWindowMode::SequenceMarks)
 {
  if (CameraShot.Mode != EDialogueCameraMode::KeepCurrent)
  { Diagnostic = TEXT("Sequence Mark QTE requires Keep Current camera to retain its source player."); return false; }
  FDialogueSequenceMarkPlan Plan;
  int32 Start = 0, End = 0;
  return ResolveSequenceWindow(Plan, Start, End, Diagnostic);
 }
 if (WindowMode != ENarrativeQTEWindowMode::TimeLimit && WindowMode != ENarrativeQTEWindowMode::UntilResolved)
 { Diagnostic = TEXT("QTE window mode is invalid."); return false; }
 return true;
}


TArray<FString> UNarrativeQTENodeInfo::GetMarkIDOptions() const
{
 return UNarrativeSequenceMarks::GetMarkIDs(SequenceAsset);
}

bool UNarrativeQTENodeInfo::ResolveSequenceWindow(FDialogueSequenceMarkPlan& Plan, int32& StartFrame, int32& EndFrame,
 FString& Diagnostic) const
{
 if (StartMarkID.IsNone() || EndMarkID.IsNone())
 { Diagnostic = TEXT("Sequence Mark QTE requires explicit Start and End Mark IDs."); return false; }
 if (!UNarrativeSequenceMarks::BuildPlan(SequenceAsset, StartMarkID, Plan, Diagnostic)) { return false; }
 const auto* End = Plan.Marks.FindByPredicate([this](const auto& Mark) { return Mark.ID == EndMarkID; });
 if (!End || !Plan.Rate.IsValid() || Plan.Rate.Numerator <= 0 || End->Frame <= Plan.StartFrame)
 { Diagnostic = TEXT("QTE End Mark must exist inside playback and occur strictly after its Start Mark."); return false; }
 StartFrame = Plan.StartFrame;
 EndFrame = End->Frame;
 for (const auto& Mark : Plan.Marks)
 {
  if (Mark.Frame >= StartFrame && Mark.Frame < EndFrame && Mark.JumpIndex != INDEX_NONE)
  { Diagnostic = TEXT("QTE windows require a linear interval; move narrative jumps to the End Mark or outside the window."); return false; }
 }
 return true;
}
