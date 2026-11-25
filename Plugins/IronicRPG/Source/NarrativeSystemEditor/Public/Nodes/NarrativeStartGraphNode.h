// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Nodes/NarrativeGraphNodeBase.h"
#include "NarrativeStartGraphNode.generated.h"

/**
 * This node is the start of the narrative graph
 */
UCLASS()
class NARRATIVESYSTEMEDITOR_API UNarrativeStartGraphNode : public UNarrativeGraphNodeBase
{
	GENERATED_BODY()

public:
	virtual void PostLoad() override;

public: // UEdGraphNode interface
	virtual FText GetNodeTitle(ENodeTitleType::Type TitleType) const override { return NSLOCTEXT("NarrativeEditor", "DefaultStartTitle", "Default Start"); }
	virtual bool CanUserDeleteNode() const override { return false; }
	virtual bool CanDuplicateNode() const override { return false; }
	virtual TSharedPtr<SGraphNode> CreateVisualWidget() override;
	virtual void AllocateDefaultPins() override;

public: // UNarrativeGraphNode interface
	virtual UEdGraphPin* CreateRPGGraphPin(EEdGraphPinDirection Direction, FName InPinName) override;

};

class SNarrativeStartGraphNode : public SNarrativeGraphNodeBase
{
public:
	SLATE_BEGIN_ARGS(SNarrativeStartGraphNode) {}
	SLATE_END_ARGS()

	void Construct(const FArguments& InArgs, UEdGraphNode* InNode)
	{
		GraphNode = InNode;
		SetCursor(EMouseCursor::CardinalCross);

		UpdateGraphNode();
	}

};
