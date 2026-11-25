// Copyright Ironic Studio. All Rights Reserved.

#include "Nodes/NarrativeNodeKnot.h"
#include "Nodes/NarrativeNodeInfo.h"

void UNarrativeNodeKnot::AllocateDefaultPins()
{
    Super::AllocateDefaultPins();
    if (!NodeInfo) { NodeInfo = NewObject<UNarrativeNodeInfo>(this, NAME_None, RF_Transactional); }
    NodeInfo->bEnabledInEditor = true;
}

void UNarrativeNodeKnot::PostLoad()
{
    Super::PostLoad();
    if (!NodeInfo) { NodeInfo = NewObject<UNarrativeNodeInfo>(this, NAME_None, RF_Transactional); }
    NodeInfo->bEnabledInEditor = true;
}

FText UNarrativeNodeKnot::GetTooltipText() const
{
    return NSLOCTEXT("NarrativeEditor", "RerouteTooltip", "Reroutes connect pins without executing behavior and cannot be disabled.");
}