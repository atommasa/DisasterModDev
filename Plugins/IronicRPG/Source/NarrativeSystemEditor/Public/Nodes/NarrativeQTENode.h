// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "Nodes/NarrativeGraphNodeBase.h"
#include "NarrativeQTENode.generated.h"

UCLASS()
class NARRATIVESYSTEMEDITOR_API UNarrativeQTENode : public UNarrativeGraphNodeBase
{
	GENERATED_BODY()

public:
	virtual FText GetNodeTitle(ENodeTitleType::Type) const override { return NSLOCTEXT("NarrativeEditor", "QTE", "QTE"); }
	virtual TSharedPtr<SGraphNode> CreateVisualWidget() override;
	virtual void AllocateDefaultPins() override;
};
