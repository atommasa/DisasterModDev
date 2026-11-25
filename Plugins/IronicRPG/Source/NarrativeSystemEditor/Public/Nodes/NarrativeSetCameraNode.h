// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "Nodes/NarrativeGraphNodeBase.h"
#include "NarrativeSetCameraNode.generated.h"

UCLASS()
class NARRATIVESYSTEMEDITOR_API UNarrativeSetCameraNode : public UNarrativeGraphNodeBase
{
	GENERATED_BODY()

public:
	virtual FText GetNodeTitle(ENodeTitleType::Type Type) const override
	{
		return NSLOCTEXT("NarrativeEditor", "SetCameraTitle", "Set Camera");
	}
	virtual TSharedPtr<SGraphNode> CreateVisualWidget() override;
	virtual void AllocateDefaultPins() override;
};
