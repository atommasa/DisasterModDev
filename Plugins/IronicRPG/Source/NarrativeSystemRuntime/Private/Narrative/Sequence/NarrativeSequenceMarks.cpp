// Copyright Ironic Studio. All Rights Reserved.

#include "Narrative/Sequence/NarrativeSequenceMarks.h"
#include "LevelSequence.h"
#include "MovieScene.h"

TArray<FString> UNarrativeSequenceMarks::GetMarkIDOptions() const { return GetMarkIDs(GetTypedOuter<ULevelSequence>()); }

TArray<FString> UNarrativeSequenceMarks::GetMarkIDs(const ULevelSequence* Sequence)
{
	TArray<FString> IDs;
	if (const auto* Scene = Sequence ? Sequence->GetMovieScene() : nullptr)
	{
		for (const auto& Mark : Scene->GetMarkedFrames())
		{
			const FName ID(*Mark.Label);
			if (!ID.IsNone()) { IDs.AddUnique(ID.ToString()); }
		}
	}
	IDs.Sort();
	IDs.Insert(TEXT("None"), 0);
	return IDs;
}

bool UNarrativeSequenceMarks::BuildPlan(const ULevelSequence* Sequence, FName StartMarkID,
	FDialogueSequenceMarkPlan& Plan, FString& Diagnostic)
{
	Plan = {};
	Diagnostic.Reset();
	const auto* Scene = Sequence ? Sequence->GetMovieScene() : nullptr;
	if (!Scene || !Scene->GetPlaybackRange().HasLowerBound() || !Scene->GetPlaybackRange().HasUpperBound() ||
		Scene->GetPlaybackRange().IsEmpty())
	{
		Diagnostic = TEXT("Sequence marks require a finite, nonempty playback range.");
		return false;
	}
	const bool bLocked = Scene->GetEvaluationType() == EMovieSceneEvaluationType::FrameLocked;
	Plan.Rate = bLocked ? Scene->GetDisplayRate() : Scene->GetTickResolution();
	auto Convert = [Scene, bLocked, &Diagnostic](int32 Input, int32& Output)
	{
		if (!bLocked) { Output = Input; return true; }
		const auto Time = FFrameRate::TransformTime(FFrameTime(Input), Scene->GetTickResolution(), Scene->GetDisplayRate());
		if (!FMath::IsNearlyZero(Time.GetSubFrame()))
		{
			Diagnostic = TEXT("Frame-locked playback bounds and narrative marks must align with display frames.");
			return false;
		}
		Output = Time.FrameNumber.Value;
		return true;
	};
	if (!Convert(Scene->GetPlaybackRange().GetLowerBoundValue().Value, Plan.PlaybackStart) ||
		!Convert(Scene->GetPlaybackRange().GetUpperBoundValue().Value, Plan.PlaybackEnd)) { return false; }
	if (int64(Plan.PlaybackEnd) - Plan.PlaybackStart > MAX_int32)
	{
		Diagnostic = TEXT("Sequence playback range is too long.");
		return false;
	}
	TSet<FName> IDs;
	TSet<int32> Frames;
	for (const auto& Native : Scene->GetMarkedFrames())
	{
		if (Native.Label.IsEmpty()) { continue; }
		const FName ID(*Native.Label);
		if (ID.IsNone() || IDs.Contains(ID))
		{
			Diagnostic = FString::Printf(TEXT("Sequence Mark ID '%s' is reserved or duplicated."), *Native.Label);
			return false;
		}
		IDs.Add(ID);
		if (Native.FrameNumber < Scene->GetPlaybackRange().GetLowerBoundValue() ||
			Native.FrameNumber > Scene->GetPlaybackRange().GetUpperBoundValue()) { continue; }
		FDialogueSequenceMark Mark;
		Mark.ID = ID;
		if (!Convert(Native.FrameNumber.Value, Mark.Frame)) { return false; }
		if (Frames.Contains(Mark.Frame))
		{
			Diagnostic = TEXT("Narrative marks must occupy distinct points on the timeline.");
			return false;
		}
		Frames.Add(Mark.Frame);
		Plan.Marks.Add(Mark);
	}
	Plan.Marks.Sort([](const auto& A, const auto& B) { return A.Frame < B.Frame; });
	auto Find = [&Plan](FName ID) { return Plan.Marks.IndexOfByPredicate([ID](const auto& Mark) { return Mark.ID == ID; }); };
	const auto* Settings = Cast<UNarrativeSequenceMarks>(
		const_cast<ULevelSequence*>(Sequence)->GetAssetUserDataOfClass(UNarrativeSequenceMarks::StaticClass()));
	TSet<FName> Configured;
	if (Settings)
	{
		for (const auto& Rule : Settings->Rules)
		{
			// Native marks are authoritative. Older assets can retain user data after a mark is deleted.
			if (!IDs.Contains(Rule.MarkID)) { continue; }
			const int32 Index = Find(Rule.MarkID);
			const bool bHasJumpTarget = IDs.Contains(Rule.JumpToMarkID);
			const int32 Jump = bHasJumpTarget ? Find(Rule.JumpToMarkID) : INDEX_NONE;
			if (Index == INDEX_NONE || Configured.Contains(Rule.MarkID) || (bHasJumpTarget && Jump == INDEX_NONE))
			{
				Diagnostic = FString::Printf(TEXT("Narrative mark rule '%s' is duplicated or outside playback, or its jump target '%s' is outside playback."),
					*Rule.MarkID.ToString(), *Rule.JumpToMarkID.ToString());
				return false;
			}
			Configured.Add(Rule.MarkID);
			Plan.Marks[Index].JumpIndex = Jump;
			Plan.Marks[Index].bAdvance = Rule.bAdvanceDialogueOnReach;
		}
	}
	Plan.StartIndex = StartMarkID.IsNone() ? INDEX_NONE : Find(StartMarkID);
	if (!StartMarkID.IsNone() && Plan.StartIndex == INDEX_NONE)
	{
		Diagnostic = FString::Printf(TEXT("Start Mark ID '%s' is missing or outside the playback range. Select a valid Start Mark or None."), *StartMarkID.ToString());
		return false;
	}
	Plan.StartFrame = Plan.StartIndex == INDEX_NONE ? Plan.PlaybackStart : Plan.Marks[Plan.StartIndex].Frame;
	if (Plan.StartIndex == INDEX_NONE && Plan.Marks.Num() && Plan.Marks[0].Frame == Plan.StartFrame) { Plan.StartIndex = 0; }
	auto Next = [&Plan](int32 Index)
	{
		return Plan.Marks[Index].JumpIndex != INDEX_NONE ? Plan.Marks[Index].JumpIndex :
			(Index + 1 < Plan.Marks.Num() ? Index + 1 : INDEX_NONE);
	};
	TArray<uint8> State;
	State.Init(0, Plan.Marks.Num());
	for (int32 Seed = 0; Seed < Plan.Marks.Num(); ++Seed)
	{
		TArray<int32> Path;
		int32 Index = Seed;
		while (Index != INDEX_NONE && State[Index] == 0)
		{
			State[Index] = 1;
			Path.Add(Index);
			Index = Next(Index);
		}
		if (Index != INDEX_NONE && State[Index] == 1)
		{
			bool bTimeAdvances = false;
			for (int32 Step = Path.Find(Index); Step < Path.Num(); ++Step)
			{
				auto& Mark = Plan.Marks[Path[Step]];
				Mark.bInCycle = true;
				bTimeAdvances |= Mark.JumpIndex == INDEX_NONE;
			}
			if (!bTimeAdvances)
			{
				Diagnostic = TEXT("Narrative marks contain a zero-time jump cycle. "
					"Loop End must jump back to a distinct Loop Start with playable time between them.");
				return false;
			}
		}
		for (int32 Step : Path) { State[Step] = 2; }
	}
	TSet<int32> Seen;
	bool bNotified = false;
	int32 Index = Plan.StartIndex == INDEX_NONE ? (Plan.Marks.Num() ? 0 : INDEX_NONE) : Plan.StartIndex;
	while (Index != INDEX_NONE && !Seen.Contains(Index))
	{
		Seen.Add(Index);
		bNotified |= Plan.Marks[Index].bAdvance;
		Index = Next(Index);
	}
	Plan.bUnnotifiedCycle = Index != INDEX_NONE && !bNotified;
	return true;
}
