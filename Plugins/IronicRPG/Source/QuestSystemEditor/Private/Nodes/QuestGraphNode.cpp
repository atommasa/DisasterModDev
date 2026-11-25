// Copyright Ironic Studio. All Rights Reserved.
#include "Nodes/QuestGraphNode.h"
#include "Nodes/RPGGraphNodeStyle.h"
#include "Narrative/Dialogue.h"
#include "Widgets/Text/STextBlock.h"

class SQuestGraphNode : public SRPGGraphNodeBase
{
public:
	SLATE_BEGIN_ARGS(SQuestGraphNode) {}
	SLATE_END_ARGS()
	void Construct(const FArguments&, UEdGraphNode* Node) { GraphNode = Node; UpdateGraphNode(); }

protected:
	virtual FLinearColor GetTitleColor() const override
	{
		// Match the Dialogue entry accent without coupling the Quest and Narrative editor modules.
		const bool bStart = GraphNode && GraphNode->IsA<UQuestStartGraphNode>();
		return FLinearColor::FromSRGBColor(bStart ? FColor(173, 87, 75) : FColor(47, 128, 96));
	}
	virtual float GetTitleColorDesaturation() const override { return 0.f; }
	virtual TSharedRef<SWidget> CreateNodeNodeCenterContent() override
	{
		const auto* Node = Cast<UQuestGraphNode>(GraphNode);
		const auto* Info = Node ? Node->GetNodeInfoAs<UQuestNodeInfo>() : nullptr;
		FString Summary;
		if (const auto* Group = Cast<UQuestObjectiveGroupNodeInfo>(Info))
		{
			Summary = Group->GroupName.ToString();
			for (const UQuestObjective* Objective : Group->Objectives)
			{
				if (!Summary.IsEmpty()) { Summary += TEXT("\n"); }
				if (!Objective) { Summary += NSLOCTEXT("QuestEditor", "MissingGoal", "Choose an Objective class").ToString(); continue; }
				const FText Role = Objective->Requirement == EQuestObjectiveRequirement::Required
					? NSLOCTEXT("QuestEditor", "Required", "Required") : NSLOCTEXT("QuestEditor", "Optional", "Optional");
				Summary += FText::Format(NSLOCTEXT("QuestEditor", "GoalSummary", "[{0}] {1}"), Role, Objective->GetDisplayLabel()).ToString();
			}
			if (Group->Objectives.IsEmpty()) { Summary += NSLOCTEXT("QuestEditor", "EmptyGroup", "Add Objectives in Details").ToString(); }
		}
		else if (const auto* End = Cast<UQuestEndNodeInfo>(Info))
		{
			Summary = (End->Result == EQuestResult::Succeeded ? NSLOCTEXT("QuestEditor", "Success", "Result: Succeeded")
				: NSLOCTEXT("QuestEditor", "Failure", "Result: Failed")).ToString();
		}
		else if (const auto* Dialogue = Cast<UQuestPlayDialogueNodeInfo>(Info))
		{
			Summary = Dialogue->DialogueClass ? Dialogue->DialogueClass->GetDisplayNameText().ToString()
				: NSLOCTEXT("QuestEditor", "MissingDialogue", "Choose a Dialogue in Details").ToString();
			Summary += TEXT("\n") + StaticEnum<EDialogueStartMode>()->GetDisplayNameTextByValue(
				static_cast<int64>(Dialogue->StartMode)).ToString();
			if (Dialogue->StartMode == EDialogueStartMode::Specific)
			{
				const auto Starts = UDialogue::GetDialogueStarts(Dialogue->DialogueClass);
				const auto* Start = Starts.FindByPredicate([Dialogue](const auto& Item) { return Item.StartId == Dialogue->StartId; });
				Summary += TEXT("  ") + (Start ? Start->Name.ToString() : NSLOCTEXT("QuestEditor", "SelectStart", "Select Start").ToString());
			}
		}
		if (Info && !Info->Notes.IsEmpty()) { if (!Summary.IsEmpty()) { Summary += TEXT("\n"); } Summary += Info->Notes.ToString(); }
		return SNew(STextBlock).Text(FText::FromString(Summary)).WrapTextAt(280.f);
	}
};

UEdGraphPin* UQuestGraphNode::CreateRPGGraphPin(EEdGraphPinDirection Direction, FName Name)
{
	UEdGraphPin* Pin = Super::CreateRPGGraphPin(Direction, Name);
	Pin->PinType.PinSubCategory = TEXT("QuestGraphPin");
	return Pin;
}
TSharedPtr<SGraphNode> UQuestGraphNode::CreateVisualWidget() { return SNew(SQuestGraphNode, this); }
void UQuestStartGraphNode::AllocateDefaultPins()
{
	SetNodeInfoObject(NewObject<UQuestNodeInfo>(this));
	CreateRPGGraphPin(EGPD_Output, TEXT(""));
}
void UQuestEndGraphNode::AllocateDefaultPins()
{
	SetNodeInfoObject(NewObject<UQuestEndNodeInfo>(this));
	CreateRPGGraphPin(EGPD_Input, TEXT(""));
}

void UQuestEndGraphNode::PostLoad()
{
	Super::PostLoad();
	const auto* Legacy = GetNodeInfoAs<UQuestNodeInfo>();
	if (Legacy && Legacy->GetClass() == UQuestNodeInfo::StaticClass())
	{
		auto* Info = NewObject<UQuestEndNodeInfo>(this);
		Info->Notes = Legacy->Notes;
		SetNodeInfoObject(Info);
	}
}

void UQuestObjectiveGroupGraphNode::AllocateDefaultPins()
{
	SetNodeInfoObject(NewObject<UQuestObjectiveGroupNodeInfo>(this));
	CreateRPGGraphPin(EGPD_Input, TEXT(""));
	CreateRPGGraphPin(EGPD_Output, TEXT("Succeeded"));
	CreateRPGGraphPin(EGPD_Output, TEXT("Failed"));
}

void UQuestPlayDialogueGraphNode::AllocateDefaultPins()
{
	SetNodeInfoObject(NewObject<UQuestPlayDialogueNodeInfo>(this));
	CreateRPGGraphPin(EGPD_Input, TEXT(""));
	CreateRPGGraphPin(EGPD_Output, TEXT("Completed"));
	CreateRPGGraphPin(EGPD_Output, TEXT("Failed"));
}

void UQuestObjectiveGroupGraphNode::PostPasteNode()
{
	Super::PostPasteNode();
	if (auto* Info = GetNodeInfoAs<UQuestObjectiveGroupNodeInfo>()) { Info->Modify(); Info->NormalizeObjectives(true); }
}
