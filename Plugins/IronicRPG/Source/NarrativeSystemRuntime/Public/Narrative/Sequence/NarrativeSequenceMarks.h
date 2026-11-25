// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/AssetUserData.h"
#include "Misc/FrameRate.h"
#include "NarrativeSequenceMarks.generated.h"

class ULevelSequence;

USTRUCT()
struct NARRATIVESYSTEMRUNTIME_API FNarrativeMarkRule
{
	GENERATED_BODY()

public:
	// The label of a native LS marked frame. Position is edited on the Sequencer ruler, never duplicated here.
	UPROPERTY(EditAnywhere, Category="Mark", meta=(GetOptions="GetMarkIDOptions"))
	FName MarkID;

	// Jump immediately when this mark is reached. None continues along the timeline.
	UPROPERTY(EditAnywhere, Category="Mark", meta=(GetOptions="GetMarkIDOptions"))
	FName JumpToMarkID;

	// Each playback request can advance its originating Dialogue node only once.
	UPROPERTY(EditAnywhere, Category="Mark")
	bool bAdvanceDialogueOnReach = false;
};

struct FDialogueSequenceMark
{
	FName ID;
	int32 Frame = 0;
	int32 JumpIndex = INDEX_NONE;
	bool bAdvance = false;
	bool bInCycle = false;
};

struct FDialogueSequenceMarkPlan
{
	TArray<FDialogueSequenceMark> Marks;
	FFrameRate Rate;
	int32 PlaybackStart = 0;
	int32 PlaybackEnd = 0;
	int32 StartFrame = 0;
	int32 StartIndex = INDEX_NONE;
	bool bUnnotifiedCycle = false;
};

// Routing metadata attached to the same LS; native Marked Frames remain the sole point/ID definitions.
UCLASS(EditInlineNew, DisplayName="Narrative Mark Rules")
class NARRATIVESYSTEMRUNTIME_API UNarrativeSequenceMarks : public UAssetUserData
{
	GENERATED_BODY()

public:
	UFUNCTION()
	TArray<FString> GetMarkIDOptions() const;
	static TArray<FString> GetMarkIDs(const ULevelSequence* Sequence);
	static bool BuildPlan(const ULevelSequence* Sequence, FName StartMarkID, FDialogueSequenceMarkPlan& Plan, FString& Diagnostic);

public:
	UPROPERTY(EditAnywhere, Category="Narrative Marks", meta=(TitleProperty="MarkID"))
	TArray<FNarrativeMarkRule> Rules;
};
