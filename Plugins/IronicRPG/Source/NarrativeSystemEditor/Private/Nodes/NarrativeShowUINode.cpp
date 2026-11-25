// Copyright Ironic Studio. All Rights Reserved.
#include "Nodes/NarrativeShowUINode.h"
#include "Nodes/NarrativeShowUINodeInfo.h"
#include "Widgets/Text/STextBlock.h"

class SNarrativeShowUIGraphNode : public SNarrativeGraphNodeBase
{
public:
	SLATE_BEGIN_ARGS(SNarrativeShowUIGraphNode) {}
	SLATE_END_ARGS()
	void Construct(const FArguments&, UEdGraphNode* Node) { GraphNode = Node; UpdateGraphNode(); }

protected:
	virtual TSharedRef<SWidget> CreateNodeNodeCenterContent() override
	{
		const TWeakObjectPtr<UNarrativeShowUINode> Node(Cast<UNarrativeShowUINode>(GraphNode));
		return SNew(STextBlock).Text_Lambda([Node]()
		{
			const auto* Info = Node.IsValid() ? Node->GetNodeInfoAs<UNarrativeShowUINodeInfo>() : nullptr;
			if (!Info) { return FText::GetEmpty(); }
			return FText::Format(NSLOCTEXT("NarrativeEditor", "ShowUISummary", "{0}\nWaits for Complete Presentation\n{1}"),
				FText::FromString(GetNameSafe(Info->WidgetClass.Get())), FText::FromName(Info->PresentationTag.GetTagName()));
		}).WrapTextAt(260.f);
	}
};

TSharedPtr<SGraphNode> UNarrativeShowUINode::CreateVisualWidget() { return SNew(SNarrativeShowUIGraphNode, this); }

void UNarrativeShowUINode::AllocateDefaultPins()
{
	SetNodeInfoObject(NewObject<UNarrativeShowUINodeInfo>(this));
	CreateRPGGraphPin(EGPD_Input, TEXT(""));
	CreateRPGGraphPin(EGPD_Output, TEXT(""));
}
