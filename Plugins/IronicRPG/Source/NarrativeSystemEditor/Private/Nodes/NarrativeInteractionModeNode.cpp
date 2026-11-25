// Copyright Ironic Studio. All Rights Reserved.
#include "Nodes/NarrativeInteractionModeNode.h"
#include "Nodes/NarrativeInteractionModeNodeInfo.h"
#include "Widgets/Text/STextBlock.h"

class SInteractionModeGraphNode : public SNarrativeGraphNodeBase
{
public:
	SLATE_BEGIN_ARGS(SInteractionModeGraphNode) {}
	SLATE_END_ARGS()
	void Construct(const FArguments& Args, UEdGraphNode* Node)
	{
		GraphNode = Node;
		SetCursor(EMouseCursor::CardinalCross);
		UpdateGraphNode();
	}

protected:
	virtual TSharedRef<SWidget> CreateNodeNodeCenterContent() override
	{
		const TWeakObjectPtr<UNarrativeInteractionModeNode> Node = Cast<UNarrativeInteractionModeNode>(GraphNode);
		return SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 2)
			[
				SNew(STextBlock)
				.Text_Lambda([Node]()
				{
					const auto* Info = Node.IsValid() ? Node->GetNodeInfoAs<UNarrativeInteractionModeNodeInfo>() : nullptr;
					const FText Mode = Info ? StaticEnum<EDialogueInteractionMode>()->GetDisplayNameTextByValue(static_cast<int64>(Info->InteractionMode)) :
						NSLOCTEXT("NarrativeEditor", "UnsetInteractionMode", "Not Set");
					return FText::Format(NSLOCTEXT("NarrativeEditor", "InteractionModeTarget", "Mode: {0}"), Mode);
				})
				.Font(FSlateFontInfo(FCoreStyle::GetDefaultFont(), 12, "Bold"))
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 2)
			[
				SNew(STextBlock)
				.Text_Lambda([Node]()
				{
					const auto* Info = Node.IsValid() ? Node->GetNodeInfoAs<UNarrativeInteractionModeNodeInfo>() : nullptr;
					if (!Info) { return FText::GetEmpty(); }
					return Info->InteractionMode == EDialogueInteractionMode::FreeMovement ?
						NSLOCTEXT("NarrativeEditor", "FreeMovementModeHint", "Automatic dialogue with gameplay controls.") :
						NSLOCTEXT("NarrativeEditor", "FocusedModeHint", "Focused dialogue presentation.");
				})
				.WrapTextAt(240.0f)
				.TextStyle(FAppStyle::Get(), "SmallText")
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 2)
			[
				SNew(STextBlock)
				.Text_Lambda([Node]()
				{
					const auto* Info = Node.IsValid() ? Node->GetNodeInfoAs<UNarrativeInteractionModeNodeInfo>() : nullptr;
					if (!Info || Info->InteractionMode != EDialogueInteractionMode::FreeMovement) { return FText::GetEmpty(); }
					return FText::Format(NSLOCTEXT("NarrativeEditor", "RetainedStoryModeCount", "Keep Story Mode: {0}"),
						FText::AsNumber(Info->KeepStoryModeParticipants.Num()));
				})
				.TextStyle(FAppStyle::Get(), "SmallText")
			];
	}
};

TSharedPtr<SGraphNode> UNarrativeInteractionModeNode::CreateVisualWidget()
{
	return SNew(SInteractionModeGraphNode, this);
}
void UNarrativeInteractionModeNode::AllocateDefaultPins()
{
	SetNodeInfoObject(NewObject<UNarrativeInteractionModeNodeInfo>(this));
	CreateRPGGraphPin(EGPD_Input, TEXT(""));
	CreateRPGGraphPin(EGPD_Output, TEXT(""));
}
