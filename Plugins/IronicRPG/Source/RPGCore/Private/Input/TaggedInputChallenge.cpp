// Copyright Ironic Studio. All Rights Reserved.
#include "Input/TaggedInputChallenge.h"
#include "Serialization/CustomVersion.h"

namespace TaggedInputChallengeVersion
{
 const FGuid GUID(0x23C9F16A, 0x7E0A4AAB, 0xB6754D5E, 0x8BDA16D1);
 constexpr int32 NormalizedMash = 1;
 FCustomVersionRegistration Registration(GUID, NormalizedMash, TEXT("IronicTaggedInputChallenge"));
}

bool FTaggedInputMashSettings::Validate(FString& Diagnostic) const
{
 if (!FMath::IsFinite(InitialProgress) || InitialProgress < 0 || InitialProgress > 1 ||
  !FMath::IsFinite(GainPerPress) || GainPerPress <= 0 || GainPerPress > 1 ||
  !FMath::IsFinite(SuccessThreshold) || SuccessThreshold <= 0 || SuccessThreshold > 1)
 { Diagnostic = TEXT("Mash requires Initial Progress in [0,1], and Gain Per Press / Success Threshold in (0,1]."); return false; }
 if (bFailOnZero && InitialProgress <= 0)
 { Diagnostic = TEXT("Mash Fail On Zero requires Initial Progress greater than zero."); return false; }
 if (bEnableOpposition && (!FMath::IsFinite(DecayInterval) || DecayInterval <= 0 ||
  !FMath::IsFinite(DecayAmount) || DecayAmount < 0 || DecayAmount > 1))
 { Diagnostic = TEXT("Mash opposition requires a finite positive interval and a decay amount in [0,1]."); return false; }
 return true;
}

bool FTaggedInputChallengeSettings::Serialize(FArchive& Ar)
{
 Ar.UsingCustomVersion(TaggedInputChallengeVersion::GUID);
 return false;
}

void FTaggedInputChallengeSettings::PostSerialize(const FArchive& Ar)
{
 if (Ar.IsLoading() && Ar.IsPersistent() && !Ar.IsTransacting() &&
  Ar.CustomVer(TaggedInputChallengeVersion::GUID) < TaggedInputChallengeVersion::NormalizedMash && InputMode == ETaggedInputChallengeMode::Mash)
 {
  Mash = FTaggedInputMashSettings();
  Mash.GainPerPress = RequiredPressCount > 0 ? 1.0 / RequiredPressCount : 0;
 }
}

bool FTaggedInputChallengeSettings::Validate(FString& Diagnostic) const
{
 if (InputMode != ETaggedInputChallengeMode::Press && InputMode != ETaggedInputChallengeMode::Mash && InputMode != ETaggedInputChallengeMode::Hold)
 { Diagnostic = TEXT("Input challenge mode is invalid."); return false; }
 if (InputMode == ETaggedInputChallengeMode::Mash && !Mash.Validate(Diagnostic)) { return false; }
 if (InputMode == ETaggedInputChallengeMode::Hold && (!FMath::IsFinite(RequiredHoldTime) || RequiredHoldTime <= 0))
 { Diagnostic = TEXT("Hold requires a finite, positive hold duration."); return false; }
 if (InputMode == ETaggedInputChallengeMode::Hold && HoldReleasePolicy != ETaggedInputHoldReleasePolicy::Reset &&
  HoldReleasePolicy != ETaggedInputHoldReleasePolicy::Retain)
 { Diagnostic = TEXT("Hold release policy is invalid."); return false; }
 return true;
}

bool FTaggedInputChallenge::Configure(const FTaggedInputChallengeSettings& InSettings, FGameplayTag InTag, FString& Diagnostic)
{
 *this = FTaggedInputChallenge();
 if (!InSettings.Validate(Diagnostic)) { return false; }
 if (!InTag.IsValid()) { Diagnostic = TEXT("Input challenge requires a valid tag."); return false; }
 Settings = InSettings;
 Tag = InTag;
 MashProgress = Settings.Mash.InitialProgress;
 bConfigured = true;
 return true;
}

bool FTaggedInputChallenge::HasMashThreshold() const
{
 // Relative tolerance preserves legacy reciprocal-count settings without granting a whole extra press.
 const double Tolerance = FMath::Min(1.e-9, FMath::Min(Settings.Mash.GainPerPress, Settings.Mash.SuccessThreshold) * 1.e-6);
 return MashProgress >= Settings.Mash.SuccessThreshold - Tolerance;
}

void FTaggedInputChallenge::EvaluateMash()
{
 if (Settings.Mash.bSucceedOnThreshold && HasMashThreshold()) { Result = ETaggedInputChallengeResult::Success; }
 else if (Settings.Mash.bFailOnZero && MashProgress <= 0) { Result = ETaggedInputChallengeResult::Depleted; }
}

bool FTaggedInputChallenge::HandleEvent(const FTaggedInputEvent& Event)
{
 if (!bConfigured || IsResolved() || Event.InputTag != Tag || !Event.SourceID.IsValid() || !Event.PressID.IsValid()) { return IsComplete(); }
 if (Event.Phase == ETaggedInputPhase::Pressed)
 {
  if (PressSources.Contains(Event.PressID)) { return false; }
  const bool bFresh = PressSources.IsEmpty();
  PressSources.Add(Event.PressID, Event.SourceID);
  // Overlapping keys for one semantic action do not multiply progress or hold time.
  if (!bFresh) { return false; }
  if (Settings.InputMode == ETaggedInputChallengeMode::Press) { Result = ETaggedInputChallengeResult::Success; }
  else if (Settings.InputMode == ETaggedInputChallengeMode::Mash)
  {
   if (PressCount < MAX_int32) { ++PressCount; }
   MashProgress = FMath::Clamp(MashProgress + Settings.Mash.GainPerPress, 0.0, 1.0);
   EvaluateMash();
  }
 }
 else if (Event.Phase == ETaggedInputPhase::Released || Event.Phase == ETaggedInputPhase::Cancelled)
 {
  const auto* Source = PressSources.Find(Event.PressID);
  if (!Source || *Source != Event.SourceID) { return false; }
  PressSources.Remove(Event.PressID);
  if (PressSources.IsEmpty()) { ApplyReleasePolicy(); }
 }
 return IsComplete();
}

bool FTaggedInputChallenge::Advance(double ActiveSeconds)
{
 if (!bConfigured || IsResolved() || !FMath::IsFinite(ActiveSeconds) || ActiveSeconds < 0) { return IsComplete(); }
 if (Settings.InputMode == ETaggedInputChallengeMode::Hold && !PressSources.IsEmpty())
 {
  HeldTime = FMath::Min(double(Settings.RequiredHoldTime), HeldTime + ActiveSeconds);
  if (HeldTime >= Settings.RequiredHoldTime) { Result = ETaggedInputChallengeResult::Success; }
 }
 else if (Settings.InputMode == ETaggedInputChallengeMode::Mash)
 {
  EvaluateMash();
  if (IsResolved()) { return IsComplete(); }
  const auto& Mash = Settings.Mash;
  if (Mash.bEnableOpposition && Mash.DecayAmount > 0 && ActiveSeconds > 0)
  {
   const double Total = DecayRemainder + ActiveSeconds;
   const double Steps = FMath::FloorToDouble((Total + Mash.DecayInterval * 1.e-9) / Mash.DecayInterval);
   if (Steps >= 1)
   {
    // Closed form avoids one iteration per decay tick during long updates or Sequence seeks.
    MashProgress = FMath::Max(0.0, MashProgress - Steps * Mash.DecayAmount);
    DecayRemainder = FMath::IsFinite(Total) ? FMath::Max(0.0, FMath::Fmod(Total, Mash.DecayInterval)) : 0;
    if (DecayRemainder > Mash.DecayInterval * (1 - 1.e-9)) { DecayRemainder = 0; }
   }
   else { DecayRemainder = Total; }
   EvaluateMash();
  }
 }
 return IsComplete();
}

ETaggedInputChallengeResult FTaggedInputChallenge::Finish()
{
 if (bConfigured && !IsResolved())
 {
  Result = Settings.InputMode == ETaggedInputChallengeMode::Mash && !Settings.Mash.bSucceedOnThreshold && HasMashThreshold()
   ? ETaggedInputChallengeResult::Success : ETaggedInputChallengeResult::Incomplete;
 }
 return Result;
}

void FTaggedInputChallenge::ApplyReleasePolicy()
{
 if (!IsResolved() && Settings.InputMode == ETaggedInputChallengeMode::Hold && Settings.HoldReleasePolicy == ETaggedInputHoldReleasePolicy::Reset)
 { HeldTime = 0; }
}

void FTaggedInputChallenge::Suspend()
{
 PressSources.Reset();
 ApplyReleasePolicy();
}

double FTaggedInputChallenge::GetRemainingHoldTime() const
{
 return bConfigured && Settings.InputMode == ETaggedInputChallengeMode::Hold && !PressSources.IsEmpty()
  ? FMath::Max(0.0, double(Settings.RequiredHoldTime) - HeldTime) : TNumericLimits<double>::Max();
}

FTaggedInputChallengeProgress FTaggedInputChallenge::GetProgress() const
{
 FTaggedInputChallengeProgress View;
 View.InputMode = Settings.InputMode;
 View.PressCount = PressCount;
 View.HeldTime = float(HeldTime);
 View.RequiredHoldTime = Settings.RequiredHoldTime;
 View.bInputHeld = !PressSources.IsEmpty();
 View.Result = Result;
 if (Settings.InputMode == ETaggedInputChallengeMode::Mash)
 {
  View.Progress = float(MashProgress);
  View.SuccessThreshold = float(Settings.Mash.SuccessThreshold);
  View.bOppositionEnabled = Settings.Mash.bEnableOpposition;
  View.bSucceedOnThreshold = Settings.Mash.bSucceedOnThreshold;
  const double Count = FMath::Max(0.0, (Settings.Mash.SuccessThreshold - Settings.Mash.InitialProgress) / Settings.Mash.GainPerPress);
  View.RequiredPressCount = FMath::CeilToInt(FMath::Min(double(MAX_int32), Count - FMath::Min(1.e-6, Count * 1.e-9)));
 }
 else if (IsComplete()) { View.Progress = 1; }
 else if (Settings.InputMode == ETaggedInputChallengeMode::Hold && Settings.RequiredHoldTime > 0)
 { View.Progress = float(HeldTime / Settings.RequiredHoldTime); }
 return View;
}
