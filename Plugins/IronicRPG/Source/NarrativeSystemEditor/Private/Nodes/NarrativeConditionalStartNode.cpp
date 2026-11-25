// Copyright Ironic Studio. All Rights Reserved.

#include "Nodes/NarrativeConditionalStartNode.h"
#include "Nodes/NarrativeConditionalStartInfo.h"
#include "Nodes/NarrativeStartGraphNode.h"
#include "EdGraph/EdGraph.h"

namespace
{
	int32 NextStartPriority(const UNarrativeConditionalStartNode& Node)
	{
		TOptional<int32> Lowest;
		if (const auto* Graph = Node.GetGraph())
		{
			for (const UEdGraphNode* Other : Graph->Nodes)
			{
				if (Other == &Node) { continue; }
				const auto* Start = Cast<UNarrativeConditionalStartNode>(Other);
				const auto* Info = Start ? Start->GetNodeInfoAs<UNarrativeConditionalStartInfo>() : nullptr;
				if (Info && (!Lowest.IsSet() || Info->Priority < Lowest.GetValue())) { Lowest = Info->Priority; }
			}
		}
		return Lowest.IsSet() ? static_cast<int32>(FMath::Max(int64(MIN_int32), int64(Lowest.GetValue()) - 10)) : 0;
	}
}

FText UNarrativeConditionalStartNode::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	const auto* Info = GetNodeInfoAs<UNarrativeConditionalStartInfo>();
	if (!Info || Info->StartName.IsNone()) { return NSLOCTEXT("NarrativeEditor", "ConditionalStartTitle", "Conditional Start"); }
	return FText::Format(NSLOCTEXT("NarrativeEditor", "NamedStartTitle", "Start: {0}"), FText::FromName(Info->StartName));
}

TSharedPtr<SGraphNode> UNarrativeConditionalStartNode::CreateVisualWidget()
{
	return SNew(SNarrativeStartGraphNode, this);
}

void UNarrativeConditionalStartNode::AllocateDefaultPins()
{
	if (!GetNarrativeNodeInfo())
	{
		auto* Info = NewObject<UNarrativeConditionalStartInfo>(this);
		Info->StartId = FGuid::NewGuid();
		Info->Priority = NextStartPriority(*this);
		SetNodeInfoObject(Info);
	}
	CreateRPGGraphPin(EGPD_Output, TEXT(""));
}

void UNarrativeConditionalStartNode::PostPasteNode()
{
	Super::PostPasteNode();
	if (auto* Info = GetNodeInfoAs<UNarrativeConditionalStartInfo>())
	{
		Info->Modify();
		Info->StartId = FGuid::NewGuid();
		Info->Priority = NextStartPriority(*this);
	}
}
