// Copyright Ironic Studio. All Rights Reserved.

#include "Nodes/NarrativeGrantQuestNode.h"
#include "Nodes/NarrativeGrantQuestNodeInfo.h"
#include "Widgets/Text/STextBlock.h"

class SNarrativeGrantQuestNode : public SNarrativeGraphNodeBase
{
public:
	SLATE_BEGIN_ARGS(SNarrativeGrantQuestNode) {}
	SLATE_END_ARGS()

	void Construct(const FArguments&, UNarrativeGrantQuestNode* Node)
	{
		GraphNode = Node;
		SetCursor(EMouseCursor::CardinalCross);
		UpdateGraphNode();
	}

protected:
	virtual TSharedRef<SWidget> CreateNodeNodeCenterContent() override
	{
		const TWeakObjectPtr<UNarrativeGrantQuestNode> Node(Cast<UNarrativeGrantQuestNode>(GraphNode));
		return SNew(STextBlock).Text_Lambda([Node]
		{
			const auto* Info = Node.IsValid() ? Node->GetNodeInfoAs<UNarrativeGrantQuestNodeInfo>() : nullptr;
			return Info && Info->QuestId.IsValid() ? FText::FromName(Info->QuestId.Id) :
				NSLOCTEXT("NarrativeEditor", "GrantQuestMissing", "Select a Quest ID");
		});
	}
};

FText UNarrativeGrantQuestNode::GetNodeTitle(ENodeTitleType::Type) const
{
	return NSLOCTEXT("NarrativeEditor", "GrantQuestTitle", "Grant Quest");
}

TSharedPtr<SGraphNode> UNarrativeGrantQuestNode::CreateVisualWidget()
{
	return SNew(SNarrativeGrantQuestNode, this);
}

void UNarrativeGrantQuestNode::AllocateDefaultPins()
{
	SetNodeInfoObject(NewObject<UNarrativeGrantQuestNodeInfo>(this));
	CreateRPGGraphPin(EGPD_Input, TEXT(""));
	CreateRPGGraphPin(EGPD_Output, TEXT("Accepted"));
	CreateRPGGraphPin(EGPD_Output, TEXT("Failed"));
}
