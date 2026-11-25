// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "Nodes/NarrativeGraphNodeBase.h"
#include "NarrativeInteractionModeNode.generated.h"

UCLASS()
class NARRATIVESYSTEMEDITOR_API UNarrativeInteractionModeNode : public UNarrativeGraphNodeBase
{
	GENERATED_BODY()
public:
	virtual FText GetNodeTitle(ENodeTitleType::Type Type) const override { return FText::FromString(TEXT("Set Interaction Mode")); }
	virtual TSharedPtr<SGraphNode> CreateVisualWidget() override;
	virtual void AllocateDefaultPins() override;
};
