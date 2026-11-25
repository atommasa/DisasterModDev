// Copyright Ironic Studio. All Rights Reserved.


#include "Nodes/NarrativeStartGraphNode.h"

void UNarrativeStartGraphNode::PostLoad()
{
	Super::PostLoad();
	if (!GetNarrativeNodeInfo()) { SetNodeInfoObject(NewObject<UNarrativeNodeInfo>(this)); }
	GetNarrativeNodeInfo()->bEnabledInEditor = true;
}

TSharedPtr<SGraphNode> UNarrativeStartGraphNode::CreateVisualWidget()
{
	return SNew(SNarrativeStartGraphNode, this);
}

void UNarrativeStartGraphNode::AllocateDefaultPins()
{
	if (!GetNarrativeNodeInfo()) { SetNodeInfoObject(NewObject<UNarrativeNodeInfo>(this)); }
	GetNarrativeNodeInfo()->bEnabledInEditor = true;
	CreateRPGGraphPin(EGPD_Output, TEXT(""));
}

UEdGraphPin* UNarrativeStartGraphNode::CreateRPGGraphPin(EEdGraphPinDirection Direction, FName InPinName)
{
	FName Category = TEXT("Output");
	FName SubCategory = TEXT("StartPin");

	UEdGraphPin* NewPin = CreatePin(Direction, Category, InPinName);
	NewPin->PinType.PinSubCategory = SubCategory;

	return NewPin;
}
