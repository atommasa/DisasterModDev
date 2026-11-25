// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Nodes/NarrativeNodeInfo.h"
#include "Narrative/DialogueCameraTypes.h"
#include "Narrative/NarrativeQTETypes.h"
#include "Narrative/Sequence/NarrativeSequenceMarks.h"
#include "NarrativeQTENodeInfo.generated.h"

// Focused tagged-input challenge. Player failure follows output 1; cancellation never follows a gameplay branch.
UCLASS(BlueprintType)
class NARRATIVESYSTEMRUNTIME_API UNarrativeQTENodeInfo : public UNarrativeNodeInfo
{
	GENERATED_BODY()

public:
	UNarrativeQTENodeInfo() { CameraShot.Mode = EDialogueCameraMode::KeepCurrent; }
	bool ValidateQTE(FString& Diagnostic) const;
 bool ResolveSequenceWindow(FDialogueSequenceMarkPlan& Plan, int32& StartFrame, int32& EndFrame, FString& Diagnostic) const;
 UFUNCTION()
 TArray<FString> GetMarkIDOptions() const;

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Input")
	FGameplayTag RequiredInputTag;
 UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Input", meta=(ShowOnlyInnerProperties))
 FTaggedInputChallengeSettings Input;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="QTE|Window", meta=(DisplayName="End Mode"))
 ENarrativeQTEWindowMode WindowMode = ENarrativeQTEWindowMode::TimeLimit;
 // Independent game-time deadline; Sequence Marks use the bound player's timeline instead.
 UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="QTE|Window",
  meta=(ClampMin="0.1", UIMin="0.1", Units="s", EditCondition="WindowMode == ENarrativeQTEWindowMode::TimeLimit", EditConditionHides))
	float TimeLimit = 2.f;
 UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="QTE|Window",
  meta=(EditCondition="WindowMode == ENarrativeQTEWindowMode::SequenceMarks", EditConditionHides))
 TObjectPtr<ULevelSequence> SequenceAsset;
 UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="QTE|Window",
  meta=(GetOptions="GetMarkIDOptions", EditCondition="WindowMode == ENarrativeQTEWindowMode::SequenceMarks", EditConditionHides))
 FName StartMarkID;
 UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="QTE|Window",
  meta=(GetOptions="GetMarkIDOptions", EditCondition="WindowMode == ENarrativeQTEWindowMode::SequenceMarks", EditConditionHides))
 FName EndMarkID;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Input")
	ENarrativeQTEWrongInputPolicy WrongInputPolicy = ENarrativeQTEWrongInputPolicy::Ignore;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="UI")
	FGameplayTag PresentationTag;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Camera")
	FDialogueCameraShot CameraShot;
};
