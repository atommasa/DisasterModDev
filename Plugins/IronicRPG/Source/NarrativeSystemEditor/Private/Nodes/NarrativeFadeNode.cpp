// Copyright Ironic Studio. All Rights Reserved.

#include "Nodes/NarrativeFadeNode.h"
#include "Nodes/NarrativeFadeNodeInfo.h"
#include "Transitions/DialogueTransitionStyle.h"
#include "Widgets/Text/STextBlock.h"

class SNarrativeFadeGraphNode : public SNarrativeGraphNodeBase
{
public:
	SLATE_BEGIN_ARGS(SNarrativeFadeGraphNode) {}
	SLATE_END_ARGS()

	void Construct(const FArguments&, UEdGraphNode* Node)
	{
		GraphNode = Node;
		SetCursor(EMouseCursor::CardinalCross);
		UpdateGraphNode();
	}

protected:
	virtual TSharedRef<SWidget> CreateNodeNodeCenterContent() override
	{
		const TWeakObjectPtr<UNarrativeFadeNode> Node = Cast<UNarrativeFadeNode>(GraphNode);
		return SNew(STextBlock).Text_Lambda([Node]()
		{
			const auto* Info = Node.IsValid() ? Node->GetNodeInfoAs<UNarrativeFadeNodeInfo>() : nullptr;
			if (!Info) { return FText::GetEmpty(); }
			const FText Action = Info->Direction == EScreenTransitionDirection::FadeOut ?
				NSLOCTEXT("NarrativeEditor", "CoverScreen", "Cover screen and hold") :
				NSLOCTEXT("NarrativeEditor", "RevealScreen", "Reveal screen; reuse held style");
			const FText Wait = Info->bWaitForCompletion ? NSLOCTEXT("NarrativeEditor", "WaitForFade", "Wait for completion") :
				NSLOCTEXT("NarrativeEditor", "ContinueDuringFade", "Continue during transition");
			const FText Style = Info->StyleOverride ? FText::FromString(Info->StyleOverride->GetName()) :
				NSLOCTEXT("NarrativeEditor", "DefaultFadeStyle", "Component default / solid black");
			return FText::Format(NSLOCTEXT("NarrativeEditor", "FadeSummary", "{0}\n{1}\n{2}"), Action, Wait, Style);
		}).WrapTextAt(260.0f);
	}
};

TSharedPtr<SGraphNode> UNarrativeFadeNode::CreateVisualWidget()
{
	return SNew(SNarrativeFadeGraphNode, this);
}

void UNarrativeFadeNode::AllocateDefaultPins()
{
	auto* Info = NewObject<UNarrativeFadeNodeInfo>(this);
	Info->Direction = GetFadeDirection();
	SetNodeInfoObject(Info);
	CreateRPGGraphPin(EGPD_Input, TEXT(""));
	CreateRPGGraphPin(EGPD_Output, TEXT(""));
}
