// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "Nodes/NarrativeNodeInfo.h"
#include "Conditions/RPGConditionQuery.h"
#include "NarrativeConditionalStartInfo.generated.h"

UENUM(BlueprintType)
enum class EDialogueStartReplay : uint8
{
	Inherit,
	Allow,
	Disallow
};

UCLASS(HideCategories=("Editor Preview"))
class NARRATIVESYSTEMRUNTIME_API UNarrativeConditionalStartInfo : public UNarrativeNodeInfo
{
	GENERATED_BODY()

public:
	bool AllowsReplay(bool bDialogueAllowsReplay) const
	{
		return Replay == EDialogueStartReplay::Inherit ? bDialogueAllowsReplay : Replay == EDialogueStartReplay::Allow;
	}

public:
	UPROPERTY()
	FGuid StartId;

	UPROPERTY(EditAnywhere, Category="Start")
	FName StartName;

	// A new entry starts as manual-only until the author enables Auto and supplies its conditions.
	UPROPERTY(EditAnywhere, Category="Start")
	bool bIncludeInAuto = false;

	UPROPERTY(EditAnywhere, Category="Start", meta=(EditCondition="bIncludeInAuto"))
	int32 Priority = 0;

	UPROPERTY(EditAnywhere, Category="Start")
	EDialogueStartReplay Replay = EDialogueStartReplay::Inherit;

	UPROPERTY(EditAnywhere, Category="Conditions", meta=(ShowOnlyInnerProperties))
	FRPGConditionQuery EnterConditions;
};
