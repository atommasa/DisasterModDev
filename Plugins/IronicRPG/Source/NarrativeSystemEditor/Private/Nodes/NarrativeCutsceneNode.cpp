// Copyright Ironic Studio. All Rights Reserved.


#include "Nodes/NarrativeCutsceneNode.h"

TSharedPtr<SGraphNode> UNarrativeCutsceneNode::CreateVisualWidget()
{
	return SNew(SNarrativeCutsceneNode, this);
}

void UNarrativeCutsceneNode::AllocateDefaultPins()
{
	SetNodeInfoObject(NewObject<UNarrativeCutsceneNodeInfo>(this));

	CreateRPGGraphPin(EEdGraphPinDirection::EGPD_Input, TEXT(""));
	CreateRPGGraphPin(EEdGraphPinDirection::EGPD_Output, TEXT(""));
}

TSharedRef<SWidget> SNarrativeCutsceneNode::CreateNodeNodeCenterContent()
{
	UNarrativeCutsceneNode* CutsceneNode = Cast<UNarrativeCutsceneNode>(GraphNode);
	if (!CutsceneNode)
	{
		return SNullWidget::NullWidget;
	}

	UNarrativeCutsceneNodeInfo* CutsceneNodeInfo = CutsceneNode->GetNodeInfoAs<UNarrativeCutsceneNodeInfo>();
	if (!CutsceneNodeInfo)
	{
		return SNullWidget::NullWidget;
	}

	if (!CutsceneNodeInfo->Cutscene)
	{
		return SNew(SVerticalBox)
			+ SVerticalBox::Slot()
			.VAlign(VAlign_Center)
			.FillContentHeight(50)
			[
				SNew(STextBlock)
					.Text(FText::FromString(TEXT("NO CUTSCENE TO PLAY")))
					.TextStyle(FAppStyle::Get(), "NormalText")
					.Font(FSlateFontInfo(FCoreStyle::GetDefaultFont(), 10, "Bold"))
					.ColorAndOpacity(FSlateColor(FLinearColor(1.0f, 0.05f, 0.05f, 1.0f)))
			];
	}

	return SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.VAlign(VAlign_Center)
		.FillContentHeight(50)
		[
			SNew(STextBlock)
				.Text_Lambda([WeakNode = TWeakObjectPtr<UNarrativeCutsceneNode>(CutsceneNode)]
				{
					const auto* Node = WeakNode.Get();
					const auto* Info = Node ? Node->GetNodeInfoAs<UNarrativeCutsceneNodeInfo>() : nullptr;
					if (!Info || !Info->Cutscene) { return FText::GetEmpty(); }
					FString Text = FString::Printf(TEXT("Play %s"), *Info->Cutscene->GetName());
					Text += Info->StartMarkID.IsNone() ? TEXT("\nStart: Playback Start / Follow Marks") :
						FString::Printf(TEXT("\nStart Mark: %s"), *Info->StartMarkID.ToString());
					return FText::FromString(Text);
				})
				.TextStyle(FAppStyle::Get(), "NormalText")
				.Font(FSlateFontInfo(FCoreStyle::GetDefaultFont(), 10, "Bold"))
				.ColorAndOpacity(FSlateColor(FLinearColor::Gray))
		];
}
