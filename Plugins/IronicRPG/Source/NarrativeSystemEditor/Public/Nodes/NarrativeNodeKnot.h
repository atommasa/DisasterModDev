// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Nodes/RPGGraphNodeKnot.h"
#include "NarrativeNodeKnot.generated.h"

class UNarrativeNodeInfo;

/**
 * Backward-compatible Narrative reroute node.
 * The implementation lives in RPGGraphEditor so Quest/Dialogue graphs can share it.
 */
UCLASS()
class NARRATIVESYSTEMEDITOR_API UNarrativeNodeKnot : public URPGGraphNodeKnot
{
    GENERATED_BODY()

public:
    virtual void AllocateDefaultPins() override;
    virtual void PostLoad() override;
    virtual FText GetTooltipText() const override;
    class UNarrativeNodeInfo* GetNarrativeNodeInfo() const { return NodeInfo; }

private:
    UPROPERTY(Instanced)
    TObjectPtr<UNarrativeNodeInfo> NodeInfo;
};

using SNarrativeNodeKnot = SRPGNodeKnot;
using SNarrativeNodeKnotPin = SRPGNodeKnotPin;
