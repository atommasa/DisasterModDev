// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Input/TaggedInputChallenge.h"
#include "NativeGameplayTags.h"
#include <limits>
#include "Serialization/MemoryWriter.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"
#include "UObject/Class.h"

namespace TaggedInputChallengeTests
{
 UE_DEFINE_GAMEPLAY_TAG_STATIC(ChallengeExpectedTag, "Test.InputChallenge.Action");
 UE_DEFINE_GAMEPLAY_TAG_STATIC(ChallengeOtherTag, "Test.InputChallenge.ChallengeOtherTag");
 FTaggedInputEvent Press()
 {
  FTaggedInputEvent Event;
  Event.InputTag = ChallengeExpectedTag; Event.SourceID = FGuid::NewGuid(); Event.PressID = FGuid::NewGuid();
  return Event;
 }
}
using namespace TaggedInputChallengeTests;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInputChallengeMash, "IronicRPG.RPGCore.InputChallenge.MashFreshLogicalPresses",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FInputChallengeMash::RunTest(const FString&)
{
 FTaggedInputChallengeSettings Settings; Settings.InputMode = ETaggedInputChallengeMode::Mash; Settings.Mash.GainPerPress = 0.5;
 FTaggedInputChallenge Challenge; FString Diagnostic; TestTrue(TEXT("Configure"), Challenge.Configure(Settings, ChallengeExpectedTag, Diagnostic));
 auto First = Press(); auto Second = Press();
 Challenge.HandleEvent(First); Challenge.HandleEvent(First); Challenge.HandleEvent(Second);
 TestEqual(TEXT("Repeat and overlapping keys count once"), Challenge.GetProgress().PressCount, 1);
 auto Stale = First; Stale.Phase = ETaggedInputPhase::Released; Stale.SourceID = FGuid::NewGuid(); Challenge.HandleEvent(Stale);
 First.Phase = ETaggedInputPhase::Released; Challenge.HandleEvent(First);
 auto Third = Press(); Challenge.HandleEvent(Third);
 TestEqual(TEXT("Another held key keeps logical action down"), Challenge.GetProgress().PressCount, 1);
 Second.Phase = Third.Phase = ETaggedInputPhase::Cancelled;
 Challenge.HandleEvent(Second); Challenge.HandleEvent(Third);
 auto Wrong = Press(); Wrong.InputTag = ChallengeOtherTag; Challenge.HandleEvent(Wrong);
 TestFalse(TEXT("Wrong tag cannot complete"), Challenge.IsComplete());
 TestTrue(TEXT("Fresh press after all terminals completes"), Challenge.HandleEvent(Press()));
 Challenge.Suspend(); TestTrue(TEXT("Completion is latched"), Challenge.IsComplete());
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInputChallengeHold, "IronicRPG.RPGCore.InputChallenge.HoldResetRetainAndCancellation",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FInputChallengeHold::RunTest(const FString&)
{
 for (const auto Policy : { ETaggedInputHoldReleasePolicy::Reset, ETaggedInputHoldReleasePolicy::Retain })
 {
  FTaggedInputChallengeSettings Settings; Settings.InputMode = ETaggedInputChallengeMode::Hold; Settings.RequiredHoldTime = 1;
  Settings.HoldReleasePolicy = Policy;
  FTaggedInputChallenge Challenge; FString Diagnostic; Challenge.Configure(Settings, ChallengeExpectedTag, Diagnostic);
  Challenge.Advance(100); TestEqual(TEXT("No held input earns no time"), Challenge.GetProgress().HeldTime, 0.f);
  auto Event = Press(); Challenge.HandleEvent(Event); Challenge.Advance(0.25);
  auto Stale = Event; Stale.SourceID = FGuid::NewGuid(); Stale.Phase = ETaggedInputPhase::Released; Challenge.HandleEvent(Stale);
  TestTrue(TEXT("Wrong source cannot release hold"), Challenge.GetProgress().bInputHeld);
  Event.Phase = ETaggedInputPhase::Cancelled; Challenge.HandleEvent(Event);
  TestEqual(TEXT("Cancel applies release policy"), Challenge.GetProgress().HeldTime,
   Policy == ETaggedInputHoldReleasePolicy::Reset ? 0.f : 0.25f);
  Challenge.HandleEvent(Press()); Challenge.Advance(0.25); Challenge.Suspend();
  TestFalse(TEXT("Suspension clears held input"), Challenge.GetProgress().bInputHeld);
  const float Before = Challenge.GetProgress().HeldTime; Challenge.Advance(10);
  TestEqual(TEXT("Suspended time cannot contribute"), Challenge.GetProgress().HeldTime, Before);
  Challenge.HandleEvent(Press()); Challenge.Advance(-1); Challenge.Advance(std::numeric_limits<double>::infinity());
  TestEqual(TEXT("Invalid deltas ignored"), Challenge.GetProgress().HeldTime, Before);
  TestTrue(TEXT("A valid interval completes hold"), Challenge.Advance(1));
 }
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInputChallengeValidation, "IronicRPG.RPGCore.InputChallenge.ValidationAndIndependentConsumers",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FInputChallengeValidation::RunTest(const FString&)
{
 FTaggedInputChallengeSettings Settings; FTaggedInputChallenge A, B; FString Diagnostic;
 TestFalse(TEXT("Invalid tag rejected"), A.Configure(Settings, FGameplayTag(), Diagnostic));
 Settings.InputMode = ETaggedInputChallengeMode::Mash; Settings.Mash.GainPerPress = 0;
 TestFalse(TEXT("Zero Mash target rejected"), A.Configure(Settings, ChallengeExpectedTag, Diagnostic));
 Settings.InputMode = ETaggedInputChallengeMode::Hold; Settings.RequiredHoldTime = -1;
 TestFalse(TEXT("Negative hold rejected"), A.Configure(Settings, ChallengeExpectedTag, Diagnostic));
 Settings.RequiredHoldTime = std::numeric_limits<float>::infinity();
 TestFalse(TEXT("Nonfinite hold rejected"), A.Configure(Settings, ChallengeExpectedTag, Diagnostic));
 Settings = FTaggedInputChallengeSettings();
 A.Configure(Settings, ChallengeExpectedTag, Diagnostic); B.Configure(Settings, ChallengeExpectedTag, Diagnostic);
 A.HandleEvent(Press()); TestTrue(TEXT("Default Press succeeds"), A.IsComplete());
 TestFalse(TEXT("ChallengeOtherTag consumer has independent state"), B.IsComplete());
 return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMashProgressThreshold, "IronicRPG.RPGCore.InputChallenge.Progress.InitialGainAndThreshold",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMashProgressThreshold::RunTest(const FString&)
{
 FTaggedInputChallengeSettings S; S.InputMode = ETaggedInputChallengeMode::Mash;
 S.Mash.InitialProgress = 0.1; S.Mash.GainPerPress = 0.2; S.Mash.SuccessThreshold = 0.7;
 FTaggedInputChallenge C; FString Diagnostic; TestTrue(TEXT("Configure progress"), C.Configure(S, ChallengeExpectedTag, Diagnostic));
 for (int32 Index = 0; Index < 3; ++Index)
 {
  auto Event = Press(); C.HandleEvent(Event); C.HandleEvent(Event); Event.Phase = ETaggedInputPhase::Released; C.HandleEvent(Event);
 }
 TestTrue(TEXT("Threshold need not equal full bar"), C.IsComplete());
 TestTrue(TEXT("Actual bar is retained at success"), FMath::IsNearlyEqual(C.GetProgress().Progress, 0.7f));
 C.Advance(100); C.HandleEvent(Press()); TestEqual(TEXT("Terminal result is latched"), C.GetProgress().PressCount, 3);
 S.Mash.InitialProgress = 0.8; C.Configure(S, ChallengeExpectedTag, Diagnostic);
 TestFalse(TEXT("Configuration does not start the input window"), C.IsResolved());
 C.Advance(0); TestTrue(TEXT("Initial goal can resolve at activation"), C.IsComplete());
 S.Mash.InitialProgress = 0; S.Mash.SuccessThreshold = 1.e-12;
 C.Configure(S, ChallengeExpectedTag, Diagnostic); C.Advance(0);
 TestFalse(TEXT("A tiny positive threshold cannot grant free success from zero"), C.IsComplete());
 C.HandleEvent(Press()); TestTrue(TEXT("Actual input can meet a tiny goal"), C.IsComplete());
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMashDecayPartition, "IronicRPG.RPGCore.InputChallenge.Progress.DecayPartitionAndDepletion",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMashDecayPartition::RunTest(const FString&)
{
 FTaggedInputChallengeSettings S; S.InputMode = ETaggedInputChallengeMode::Mash;
 S.Mash.InitialProgress = 0.8; S.Mash.bEnableOpposition = true; S.Mash.DecayInterval = 0.2; S.Mash.DecayAmount = 0.15;
 S.Mash.bFailOnZero = true;
 FTaggedInputChallenge A, B; FString Diagnostic; A.Configure(S, ChallengeExpectedTag, Diagnostic); B.Configure(S, ChallengeExpectedTag, Diagnostic);
 A.Advance(0.65); for (int32 Index = 0; Index < 13; ++Index) { B.Advance(0.05); }
 TestTrue(TEXT("Hitch and small frames have identical decay"), FMath::IsNearlyEqual(A.GetProgress().Progress, B.GetProgress().Progress));
 TestTrue(TEXT("Three whole intervals deducted"), FMath::IsNearlyEqual(A.GetProgress().Progress, 0.35f));
 A.Advance(10); TestEqual(TEXT("Zero resolves distinct failure"), A.GetResult(), ETaggedInputChallengeResult::Depleted);
 A.HandleEvent(Press()); TestEqual(TEXT("Input cannot revive a depleted request"), A.GetProgress().Progress, 0.f);
 S.Mash.bFailOnZero = false; A.Configure(S, ChallengeExpectedTag, Diagnostic); A.Advance(1.e12);
 TestFalse(TEXT("Without zero failure, empty bar remains playable"), A.IsResolved());
 A.HandleEvent(Press()); TestTrue(TEXT("Fresh input refills"), A.GetProgress().Progress > 0);
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMashDelayedSettlement, "IronicRPG.RPGCore.InputChallenge.Progress.DelayedSettlementAndClamp",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMashDelayedSettlement::RunTest(const FString&)
{
 FTaggedInputChallengeSettings S; S.InputMode = ETaggedInputChallengeMode::Mash;
 S.Mash.InitialProgress = 0.6; S.Mash.GainPerPress = 0.9; S.Mash.SuccessThreshold = 0.5; S.Mash.bSucceedOnThreshold = false;
 S.Mash.bEnableOpposition = true; S.Mash.DecayInterval = 0.2; S.Mash.DecayAmount = 0.3;
 FTaggedInputChallenge C; FString Diagnostic; C.Configure(S, ChallengeExpectedTag, Diagnostic); C.HandleEvent(Press());
 TestEqual(TEXT("Bar clamps at one"), C.GetProgress().Progress, 1.f);
 TestFalse(TEXT("Full bar is not final with delayed settlement"), C.IsResolved());
 C.Advance(0.4); TestTrue(TEXT("Full bar can decay below target"), C.GetProgress().Progress < 0.5);
 TestEqual(TEXT("Final low value fails"), C.Finish(), ETaggedInputChallengeResult::Incomplete);
 C.Configure(S, ChallengeExpectedTag, Diagnostic); C.Advance(0);
 TestEqual(TEXT("Final high value succeeds"), C.Finish(), ETaggedInputChallengeResult::Success);
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMashSuspendPhase, "IronicRPG.RPGCore.InputChallenge.Progress.SuspendPreservesDecayPhase",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMashSuspendPhase::RunTest(const FString&)
{
 FTaggedInputChallengeSettings S; S.InputMode = ETaggedInputChallengeMode::Mash;
 S.Mash.InitialProgress = 0.6; S.Mash.bEnableOpposition = true; S.Mash.DecayInterval = 0.2; S.Mash.DecayAmount = 0.1;
 FTaggedInputChallenge C; FString Diagnostic; C.Configure(S, ChallengeExpectedTag, Diagnostic);
 C.Advance(0.15); C.Suspend(); C.Advance(0.04);
 TestTrue(TEXT("Suspending does not clear progress or invent elapsed time"), FMath::IsNearlyEqual(C.GetProgress().Progress, 0.6f));
 C.Advance(0.01); TestTrue(TEXT("Remaining interval resumes"), FMath::IsNearlyEqual(C.GetProgress().Progress, 0.5f));
 C.Advance(-1); C.Advance(std::numeric_limits<double>::quiet_NaN());
 TestTrue(TEXT("Invalid time cannot change score"), FMath::IsNearlyEqual(C.GetProgress().Progress, 0.5f));
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMashProgressValidation, "IronicRPG.RPGCore.InputChallenge.Progress.Validation",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMashProgressValidation::RunTest(const FString&)
{
 FString Diagnostic;
 for (int32 Case = 0; Case < 7; ++Case)
 {
  FTaggedInputMashSettings S;
  if (Case == 0) { S.GainPerPress = 0; }
  if (Case == 1) { S.GainPerPress = 1.1; }
  if (Case == 2) { S.InitialProgress = std::numeric_limits<double>::quiet_NaN(); }
  if (Case == 3) { S.SuccessThreshold = 0; }
  if (Case == 4) { S.bFailOnZero = true; }
  if (Case == 5) { S.bEnableOpposition = true; S.DecayInterval = 0; }
  if (Case == 6) { S.bEnableOpposition = true; S.DecayAmount = std::numeric_limits<double>::infinity(); }
  TestFalse(TEXT("Invalid progress settings rejected"), S.Validate(Diagnostic));
 }
 FTaggedInputMashSettings S; S.DecayInterval = -1; TestTrue(TEXT("Inactive opposition fields ignored"), S.Validate(Diagnostic));
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMashLegacySerialization, "IronicRPG.RPGCore.InputChallenge.Progress.LegacyTaggedSerialization",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMashLegacySerialization::RunTest(const FString&)
{
 for (int32 Count : { 3, 49, 0 })
 {
  FTaggedInputChallengeSettings Legacy, Defaults; Legacy.InputMode = ETaggedInputChallengeMode::Mash; Legacy.RequiredPressCount = Count;
  TArray<uint8> Bytes; FMemoryWriter RawWriter(Bytes, true); FObjectAndNameAsStringProxyArchive Writer(RawWriter, false);
  // Emulate the previous tagged fields: native Serialize is deliberately bypassed, so no new custom version is written.
  FTaggedInputChallengeSettings::StaticStruct()->SerializeTaggedProperties(Writer, reinterpret_cast<uint8*>(&Legacy),
   FTaggedInputChallengeSettings::StaticStruct(), reinterpret_cast<const uint8*>(&Defaults));
  FMemoryReader RawReader(Bytes, true); FObjectAndNameAsStringProxyArchive Reader(RawReader, false);
  Reader.SetCustomVersions(Writer.GetCustomVersions());
  FTaggedInputChallengeSettings Loaded; FTaggedInputChallengeSettings::StaticStruct()->SerializeItem(Reader, &Loaded, nullptr);
  FString Diagnostic; FTaggedInputChallenge C;
  if (Count == 0) { TestFalse(TEXT("Legacy invalid count is not silently repaired"), Loaded.Validate(Diagnostic)); continue; }
  TestTrue(TEXT("Legacy count converted"), FMath::IsNearlyEqual(Loaded.Mash.GainPerPress, 1.0 / Count));
  C.Configure(Loaded, ChallengeExpectedTag, Diagnostic);
  for (int32 Index = 0; Index < Count - 1; ++Index)
  { auto Event = Press(); C.HandleEvent(Event); Event.Phase = ETaggedInputPhase::Released; C.HandleEvent(Event); }
  TestFalse(TEXT("Migration preserves the required number of presses"), C.IsComplete());
  C.HandleEvent(Press()); TestTrue(TEXT("Exact legacy final press completes"), C.IsComplete());
 }
 return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMashVersionedSerialization, "IronicRPG.RPGCore.InputChallenge.Progress.VersionedRoundTrip",
 EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMashVersionedSerialization::RunTest(const FString&)
{
 FTaggedInputChallengeSettings Source; Source.InputMode = ETaggedInputChallengeMode::Mash;
 Source.RequiredPressCount = 17; Source.Mash.GainPerPress = 0.37; Source.Mash.InitialProgress = 0.23;
 Source.Mash.bEnableOpposition = true; Source.Mash.DecayInterval = 0.7; Source.Mash.bSucceedOnThreshold = false;
 TArray<uint8> Bytes; FMemoryWriter RawWriter(Bytes, true); FObjectAndNameAsStringProxyArchive Writer(RawWriter, false);
 FTaggedInputChallengeSettings::StaticStruct()->SerializeItem(Writer, &Source, nullptr);
 FMemoryReader RawReader(Bytes, true); FObjectAndNameAsStringProxyArchive Reader(RawReader, false);
 Reader.SetCustomVersions(Writer.GetCustomVersions());
 FTaggedInputChallengeSettings Loaded; FTaggedInputChallengeSettings::StaticStruct()->SerializeItem(Reader, &Loaded, nullptr);
 TestEqual(TEXT("Versioned gain is not remigrated from the stale legacy field"), Loaded.Mash.GainPerPress, 0.37);
 TestEqual(TEXT("Initial progress roundtrip"), Loaded.Mash.InitialProgress, 0.23);
 TestEqual(TEXT("Decay interval roundtrip"), Loaded.Mash.DecayInterval, 0.7);
 TestFalse(TEXT("Delayed policy roundtrip"), Loaded.Mash.bSucceedOnThreshold);
 return true;
}
#endif
