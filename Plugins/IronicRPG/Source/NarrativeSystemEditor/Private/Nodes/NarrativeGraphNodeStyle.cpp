// Copyright Ironic Studio. All Rights Reserved.


#include "Nodes/NarrativeGraphNodeStyle.h"
#include "Nodes/NarrativeGraphNodeBase.h"
#include "Nodes/NarrativeBranchNode.h"
#include "Nodes/NarrativeCutsceneNode.h"
#include "Nodes/NarrativeDialogueNode.h"
#include "Nodes/NarrativeInteractionModeNode.h"
#include "Nodes/NarrativePlayerOptionsNode.h"
#include "Nodes/NarrativeSetCameraNode.h"
#include "Nodes/NarrativeMoveSpeakerNode.h"
#include "Nodes/NarrativeGrantQuestNode.h"
#include "Nodes/NarrativeFadeNode.h"
#include "Nodes/NarrativeQTENode.h"
#include "Nodes/NarrativeShowUINode.h"
#include "Nodes/NarrativeSetVariablesNode.h"
#include "Nodes/NarrativeStartGraphNode.h"
#include "Nodes/NarrativeConditionalStartNode.h"
#include "NarrativeEditorUtils.h"
#include "Widgets/Text/STextBlock.h"

TSharedRef<SWidget> SNarrativeGraphNodeBase::CreateNodeNodeContentArea()
{
    const TWeakObjectPtr<UEdGraphNode> Node(GraphNode);
    return SNew(SVerticalBox)
        + SVerticalBox::Slot().AutoHeight()
        [
            SRPGGraphNodeBase::CreateNodeNodeContentArea()
        ]
        + SVerticalBox::Slot().AutoHeight().HAlign(HAlign_Center)
        [
            SNew(STextBlock)
                .Text_Lambda([Node]() { return FNarrativeEditorUtils::GetNodePreviewStatus(FNarrativeEditorUtils::GetNodeInfo(Node.Get())); })
                .Visibility_Lambda([Node]()
                {
                    return FNarrativeEditorUtils::GetNodePreviewStatus(FNarrativeEditorUtils::GetNodeInfo(Node.Get())).IsEmpty() ?
                        EVisibility::Collapsed : EVisibility::Visible;
                })
                .ColorAndOpacity(FLinearColor(1.0f, 0.7f, 0.1f))
                .Font(FCoreStyle::GetDefaultFontStyle("Bold", 9))
        ];
}

FLinearColor SNarrativeGraphNodeBase::GetTitleColor() const
{
    const UNarrativeNodeInfo* Info = GetNarrativeNodeInfo();
    if (FNarrativeEditorUtils::CanDisableNode(GraphNode) && Info && !Info->bEnabledInEditor)
    {
        return FLinearColor::FromSRGBColor(FColor(68, 72, 77)); // Disabled: #44484D.
    }

    // Moderately saturated sRGB accents follow the categories in UNarrativeGraphSchema.
    if (GraphNode)
    {
        if (GraphNode->IsA<UNarrativeDialogueNode>() || GraphNode->IsA<UNarrativePlayerOptionsNode>())
        {
            return FLinearColor::FromSRGBColor(FColor(47, 120, 172)); // Dialogue Nodes: #2F78AC.
        }
        if (GraphNode->IsA<UNarrativeCutsceneNode>() || GraphNode->IsA<UNarrativeInteractionModeNode>() ||
            GraphNode->IsA<UNarrativeSetCameraNode>() || GraphNode->IsA<UNarrativeFadeNode>() ||
            GraphNode->IsA<UNarrativeQTENode>() || GraphNode->IsA<UNarrativeShowUINode>() || GraphNode->IsA<UNarrativeMoveSpeakerNode>())
        {
            return FLinearColor::FromSRGBColor(FColor(135, 84, 168)); // Presentation Nodes: #8754A8.
        }
        if (GraphNode->IsA<UNarrativeBranchNode>())
        {
            return FLinearColor::FromSRGBColor(FColor(155, 109, 37)); // Flow Nodes: #9B6D25.
        }
        if (GraphNode->IsA<UNarrativeSetVariablesNode>() || GraphNode->IsA<UNarrativeGrantQuestNode>())
        {
            return FLinearColor::FromSRGBColor(FColor(47, 128, 96)); // Game Logic Nodes: #2F8060.
        }
        if (GraphNode->IsA<UNarrativeStartGraphNode>() || GraphNode->IsA<UNarrativeConditionalStartNode>())
        {
            return FLinearColor::FromSRGBColor(FColor(173, 87, 75)); // Entry: #AD574B.
        }
    }
    return FLinearColor::FromSRGBColor(FColor(98, 103, 109)); // Unclassified: #62676D.
}

UNarrativeNodeInfo* SNarrativeGraphNodeBase::GetNarrativeNodeInfo() const
{
	return GraphNode ? Cast<UNarrativeGraphNodeBase>(GraphNode)->GetNarrativeNodeInfo() : nullptr;
}
