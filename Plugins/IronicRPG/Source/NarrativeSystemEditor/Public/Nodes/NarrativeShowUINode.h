// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "Nodes/NarrativeGraphNodeBase.h"
#include "NarrativeShowUINode.generated.h"

UCLASS()
class NARRATIVESYSTEMEDITOR_API UNarrativeShowUINode : public UNarrativeGraphNodeBase
{
	GENERATED_BODY()

public:
	virtual FText GetNodeTitle(ENodeTitleType::Type) const override { return NSLOCTEXT("NarrativeEditor", "ShowUI", "Show UI"); }
	virtual TSharedPtr<SGraphNode> CreateVisualWidget() override;
	virtual void AllocateDefaultPins() override;
};
