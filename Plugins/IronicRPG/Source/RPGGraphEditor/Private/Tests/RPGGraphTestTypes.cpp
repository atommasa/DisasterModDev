// Copyright Ironic Studio. All Rights Reserved.
#include "Tests/RPGGraphTestTypes.h"
#include "Nodes/RPGGraphNodeStyle.h"
#include "Nodes/RPGGraphNodeKnot.h"
#include "RPGGraphEditorUtils.h"
#include "EdGraphSchema_K2.h"
#include "Widgets/Text/STextBlock.h"

class SRPGGraphFixtureNode : public SRPGGraphNodeBase
{
public:
	SLATE_BEGIN_ARGS(SRPGGraphFixtureNode) {}
	SLATE_END_ARGS()
	void Construct(const FArguments&, UEdGraphNode* Node) { GraphNode = Node; UpdateGraphNode(); }
protected:
	virtual TSharedRef<SWidget> CreateNodeNodeCenterContent() override
	{
		const auto* Node = Cast<URPGGraphNodeBase>(GraphNode);
		const auto* Payload = Node ? Node->GetNodeInfoAs<URPGGraphFixturePayload>() : nullptr;
		return SNew(STextBlock).Text(FText::AsNumber(Payload ? Payload->Value : -1));
	}
};

void URPGGraphFixtureNode::AllocateDefaultPins()
{
	SetNodeInfoObject(NewObject<URPGGraphFixturePayload>(this));
	CreateRPGGraphPin(EGPD_Input, TEXT("In"));
	CreateRPGGraphPin(EGPD_Output, TEXT("Out"));
}
void URPGGraphFixtureEntry::AllocateDefaultPins()
{
	SetNodeInfoObject(NewObject<URPGGraphFixturePayload>(this));
	CreateRPGGraphPin(EGPD_Output, TEXT("Start"));
}
TSharedPtr<SGraphNode> URPGGraphFixtureNode::CreateVisualWidget() { return SNew(SRPGGraphFixtureNode, this); }
void URPGGraphFixtureNode::CreateCallableBindingParameterPins(UK2Node_EditablePinBase* Node)
{
	FEdGraphPinType Type;
	Type.PinCategory = UEdGraphSchema_K2::PC_Int;
	FRPGGraphEditorUtils::CreateUserDefinedPinFor(Node, TEXT("FixtureValue"), Type, EGPD_Output);
}
void URPGGraphFixtureSchema::CreateDefaultNodesForGraph(UEdGraph& Graph) const
{
	FRPGNewNodeAction Action(FText(), FText(), FText(), URPGGraphFixtureEntry::StaticClass());
	Action.PerformAction(&Graph, nullptr, FVector2D::ZeroVector);
}
bool URPGGraphFixtureSchema::SupportsNodeClass(const UClass* Class) const
{
	return Class && (Class->IsChildOf(URPGGraphFixtureNode::StaticClass()) || Class == URPGGraphNodeKnot::StaticClass());
}
