// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "Nodes/NarrativeGraphNodeBase.h"
#include "NarrativeConditionalStartNode.generated.h"

UCLASS()
class NARRATIVESYSTEMEDITOR_API UNarrativeConditionalStartNode : public UNarrativeGraphNodeBase
{
	GENERATED_BODY()

public:
	virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override;
	virtual TSharedPtr<SGraphNode> CreateVisualWidget() override;
	virtual void AllocateDefaultPins() override;
	virtual void PostPasteNode() override;
};
