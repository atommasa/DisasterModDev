// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "Narrative/NarrativeQTETypes.h"
#include "Narrative/NarrativePresentationWidget.h"
#include "Narrative/NarrativePlaybackTypes.h"
#include "Transitions/ScreenTransitionTypes.h"
#include "NarrativeNodeEvents.generated.h"

class UNarrativeNodeInfo;

UENUM(BlueprintType)
enum class ENarrativeSequenceEventType : uint8 { Started, GraphYielded, Completed, Cancelled, Failed };

// Internal dispatch values. Only the parameters declared by the node's signature are exposed to Blueprint.
struct FNarrativeNodeEventData
{
 ENarrativeQTEResult QTEResult = ENarrativeQTEResult::Success;
 ENarrativeUIResult UIResult = ENarrativeUIResult::Completed;
 EScreenTransitionResult FadeResult = EScreenTransitionResult::Completed;
 EDialogueInteractionMode PreviousMode = EDialogueInteractionMode::Focused;
 EDialogueInteractionMode NewMode = EDialogueInteractionMode::Focused;
 ENarrativeSequenceEventType EventType = ENarrativeSequenceEventType::Started;
 FName MarkID;
};

// Reflection templates shared by editor pin creation and runtime signature validation; not callable Blueprint commands.
UCLASS()
class NARRATIVESYSTEMRUNTIME_API UNarrativeNodeEventSignatures : public UObject
{
 GENERATED_BODY()
public:
 static UFunction* Find(const UNarrativeNodeInfo* Info);
 static bool Matches(const UFunction* Function, const UFunction* Signature);

 // Called once after QTE cleanup and before its output. Success/Timeout/WrongInput only; bSuccess is derived from Result.
 UFUNCTION()
 void QTEResolved(bool bSuccess, ENarrativeQTEResult Result) {}
 // Called after this presentation page is cleaned up, including cancellation and creation failure.
 UFUNCTION()
 void PresentationFinished(ENarrativeUIResult Result) {}
 // Called after the complete variable batch is applied. Read updated values from this Dialogue instance.
 UFUNCTION()
 void VariablesApplied() {}
 // Called after a valid camera shot is applied. This does not wait for the camera blend to finish.
 UFUNCTION()
 void CameraApplied() {}
 // Called after the interaction mode is applied. PreviousMode and NewMode are the actual modes and may be equal.
 UFUNCTION()
 void InteractionModeApplied(EDialogueInteractionMode PreviousMode, EDialogueInteractionMode NewMode) {}
 // Reports actual fade completion, cancellation or failure, including non-waiting fades. This does not delay the Graph.
 UFUNCTION()
 void FadeFinished(EScreenTransitionResult Result) {}
 // Reports playback start, one Graph handoff, and its terminal result. Only GraphYielded supplies a MarkID.
 UFUNCTION()
 void SequenceEvent(ENarrativeSequenceEventType EventType, FName MarkID) {}
};
