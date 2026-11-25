// Copyright Ironic Studio. All Rights Reserved.

#include "Nodes/NarrativeMoveSpeakerNode.h"
#include "Nodes/NarrativeMoveSpeakerNodeInfo.h"
#include "Narrative/Dialogue.h"
#include "Widgets/Text/STextBlock.h"

class SNarrativeMoveSpeakerNode : public SNarrativeGraphNodeBase
{
public:
	SLATE_BEGIN_ARGS(SNarrativeMoveSpeakerNode) {}
	SLATE_END_ARGS()

	void Construct(const FArguments&, UNarrativeMoveSpeakerNode* Node)
	{
		GraphNode = Node;
		SetCursor(EMouseCursor::CardinalCross);
		UpdateGraphNode();
	}

protected:
	virtual TSharedRef<SWidget> CreateNodeNodeCenterContent() override
	{
		const TWeakObjectPtr<UNarrativeMoveSpeakerNode> Node(Cast<UNarrativeMoveSpeakerNode>(GraphNode));
		return SNew(STextBlock).WrapTextAt(260.f).Text_Lambda([Node]
		{
			const auto* Info = Node.IsValid() ? Node->GetNodeInfoAs<UNarrativeMoveSpeakerNodeInfo>() : nullptr;
			if (!Info) { return FText::GetEmpty(); }
			const auto* Blueprint = Node->GetNarrativeAsset();
			const auto* Definition = Blueprint && Blueprint->GeneratedClass ? Blueprint->GeneratedClass->GetDefaultObject<UDialogue>() : nullptr;
			FText SpeakerName = NSLOCTEXT("NarrativeEditor", "MoveSpeakerMissing", "Choose a speaker");
			if (Definition && Info->Movement.SpeakerGuid.IsValid())
			{
				const FSpeakerData* Speaker = Definition->Speakers.FindByPredicate([Info](const FSpeakerData& Entry)
				{
					return Entry.SpeakerGuid == Info->Movement.SpeakerGuid;
				});
				if (Speaker)
				{
					SpeakerName = Speaker->SpeakerSource == ESpeakerSource::CharacterId ?
						FText::FromString(Speaker->SpeakerId.ToString()) : Speaker->SpeakerName;
				}
			}
			const FText Point = Info->Movement.PointName.IsNone() ?
				NSLOCTEXT("NarrativeEditor", "MoveSpeakerMissingPoint", "Choose a point name") : FText::FromName(Info->Movement.PointName);
			return FText::Format(NSLOCTEXT("NarrativeEditor", "MoveSpeakerSummary", "{0} → {1}"), SpeakerName, Point);
		});
	}
};

FText UNarrativeMoveSpeakerNode::GetNodeTitle(ENodeTitleType::Type Type) const
{
	return NSLOCTEXT("NarrativeEditor", "MoveSpeakerTitle", "Move Speaker");
}

TSharedPtr<SGraphNode> UNarrativeMoveSpeakerNode::CreateVisualWidget()
{
	return SNew(SNarrativeMoveSpeakerNode, this);
}

void UNarrativeMoveSpeakerNode::AllocateDefaultPins()
{
	SetNodeInfoObject(NewObject<UNarrativeMoveSpeakerNodeInfo>(this));
	CreateRPGGraphPin(EGPD_Input, TEXT(""));
	CreateRPGGraphPin(EGPD_Output, TEXT("Arrived"));
	CreateRPGGraphPin(EGPD_Output, TEXT("Failed"));
}
