// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
class UQuestGraph;

namespace QuestRuntime
{
	bool ValidateGraph(const UQuestGraph* Graph, TMap<FGuid, int32>& Indices, FString& Diagnostic);
}
