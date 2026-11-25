// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "DialogueBlueprintGeneratedClass.generated.h"

class UNarrativeRuntimeGraph;

/**
 * 
 */
UCLASS()
class NARRATIVESYSTEMRUNTIME_API UDialogueBlueprintGeneratedClass : public UBlueprintGeneratedClass
{
	GENERATED_BODY()

public:
	// Compiled content retained by the generated class in cooked builds.
	UPROPERTY()
	TObjectPtr<UNarrativeRuntimeGraph> RuntimeGraph;
};
