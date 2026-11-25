// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "Nodes/NarrativeNodeInfo.h"
#include "Transitions/ScreenTransitionTypes.h"
#include "NarrativeFadeNodeInfo.generated.h"

class UDialogueTransitionStyle;

// Fade Out covers the screen; Fade In reveals it. A held overlay is shared by subsequent fade nodes.
UCLASS()
class NARRATIVESYSTEMRUNTIME_API UNarrativeFadeNodeInfo : public UNarrativeNodeInfo
{
	GENERATED_BODY()

public:
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Transition")
	EScreenTransitionDirection Direction = EScreenTransitionDirection::FadeOut;

	// Null uses the component default. Fade In reuses an existing overlay's appearance.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Transition")
	TObjectPtr<UDialogueTransitionStyle> StyleOverride;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Transition")
	bool bWaitForCompletion = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Playback")
	FScreenTransitionPlayback Playback;

	// Applied when creating a material overlay; Fade In preserves the current material instance.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Material Parameters",
		meta=(MaterialSource="StyleOverride.Appearance.Material", MaterialParameterDefaults="StyleOverride.Appearance.Parameters"))
	FMaterialParameterOverrides ParameterOverrides;
};
