// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "Nodes/NarrativeGraphNodeBase.h"
#include "NarrativeGrantQuestNode.generated.h"

UCLASS()
class NARRATIVESYSTEMEDITOR_API UNarrativeGrantQuestNode : public UNarrativeGraphNodeBase
{
	GENERATED_BODY()

public:
	virtual FText GetNodeTitle(ENodeTitleType::Type Type) const override;
	virtual TSharedPtr<SGraphNode> CreateVisualWidget() override;
	virtual void AllocateDefaultPins() override;
};
