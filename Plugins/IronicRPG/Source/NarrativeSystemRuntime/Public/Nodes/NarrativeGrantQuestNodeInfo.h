// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "DataTypes/RPGId.h"
#include "Nodes/NarrativeNodeInfo.h"
#include "NarrativeGrantQuestNodeInfo.generated.h"

UCLASS(BlueprintType)
class NARRATIVESYSTEMRUNTIME_API UNarrativeGrantQuestNodeInfo : public UNarrativeNodeInfo
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Quest", meta=(IdType="Quest"))
	FRPGId QuestId;
};
