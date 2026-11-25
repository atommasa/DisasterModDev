// Copyright Ironic Studio. All Rights Reserved.
#include "Nodes/NarrativeQTENode.h"
#include "Nodes/NarrativeQTENodeInfo.h"
#include "LevelSequence.h"
#include "Widgets/Text/STextBlock.h"

class SNarrativeQTEGraphNode : public SNarrativeGraphNodeBase
{
public:
	SLATE_BEGIN_ARGS(SNarrativeQTEGraphNode) {} SLATE_END_ARGS()
	void Construct(const FArguments&, UEdGraphNode* Node)
	{
		GraphNode = Node;
		SetCursor(EMouseCursor::CardinalCross);
		UpdateGraphNode();
	}

protected:
	virtual TSharedRef<SWidget> CreateNodeNodeCenterContent() override
	{
		const auto WeakNode = TWeakObjectPtr<UNarrativeQTENode>(Cast<UNarrativeQTENode>(GraphNode));
		return SNew(STextBlock).WrapTextAt(280).Text_Lambda([WeakNode]
		{
			const auto* Info = WeakNode.IsValid() ? WeakNode->GetNodeInfoAs<UNarrativeQTENodeInfo>() : nullptr;
			if (!Info) { return FText::GetEmpty(); }
   const FText Window = Info->WindowMode == ENarrativeQTEWindowMode::UntilResolved ?
    NSLOCTEXT("NarrativeEditor", "QTEUntilResolved", "Until resolved (no deadline)") : Info->WindowMode == ENarrativeQTEWindowMode::SequenceMarks ?
    FText::Format(NSLOCTEXT("NarrativeEditor", "QTESequenceWindow", "LS: {0}\nWindow: {1} -> {2}"),
     FText::FromString(GetNameSafe(Info->SequenceAsset)), FText::FromName(Info->StartMarkID), FText::FromName(Info->EndMarkID)) :
    FText::Format(NSLOCTEXT("NarrativeEditor", "QTETimeWindow", "Time limit: {0}s"), FText::AsNumber(Info->TimeLimit));
   FText Action = NSLOCTEXT("NarrativeEditor", "QTEPressMode", "Press");
   if (Info->Input.InputMode == ETaggedInputChallengeMode::Mash)
   {
    const auto& Mash = Info->Input.Mash;
    Action = FText::Format(NSLOCTEXT("NarrativeEditor", "QTEMashProgress", "Mash +{0}, start {1}, target {2}\n{3}{4}{5}"),
     FText::AsPercent(Mash.GainPerPress), FText::AsPercent(Mash.InitialProgress), FText::AsPercent(Mash.SuccessThreshold),
     Mash.bSucceedOnThreshold ? NSLOCTEXT("NarrativeEditor", "QTEImmediate", "Immediate") :
      NSLOCTEXT("NarrativeEditor", "QTEFinal", "Judged at end"),
     Mash.bEnableOpposition ? FText::Format(NSLOCTEXT("NarrativeEditor", "QTEDecay", "; -{0} / {1}s"),
      FText::AsPercent(Mash.DecayAmount), FText::AsNumber(Mash.DecayInterval)) : FText::GetEmpty(),
     Mash.bFailOnZero ? NSLOCTEXT("NarrativeEditor", "QTEZeroFail", "; zero fails") : FText::GetEmpty());
   }
   else if (Info->Input.InputMode == ETaggedInputChallengeMode::Hold)
   {
    Action = FText::Format(NSLOCTEXT("NarrativeEditor", "QTEHoldMode", "Hold {0}s ({1} on release)"),
     FText::AsNumber(Info->Input.RequiredHoldTime), Info->Input.HoldReleasePolicy == ETaggedInputHoldReleasePolicy::Reset ?
     NSLOCTEXT("NarrativeEditor", "QTEHoldReset", "reset") : NSLOCTEXT("NarrativeEditor", "QTEHoldRetain", "retain"));
   }
   return FText::Format(NSLOCTEXT("NarrativeEditor", "QTESummaryModes", "{3} {0}\n{1}\nWrong input: {2}\nFocused only"),
    FText::FromName(Info->RequiredInputTag.GetTagName()), Window,
    Info->WrongInputPolicy == ENarrativeQTEWrongInputPolicy::Ignore ?
    NSLOCTEXT("NarrativeEditor", "IgnoreQTEInput", "Ignore") : NSLOCTEXT("NarrativeEditor", "FailQTEInput", "Fail"), Action);
		});
	}
};

TSharedPtr<SGraphNode> UNarrativeQTENode::CreateVisualWidget() { return SNew(SNarrativeQTEGraphNode, this); }

void UNarrativeQTENode::AllocateDefaultPins()
{
	SetNodeInfoObject(NewObject<UNarrativeQTENodeInfo>(this));
	CreateRPGGraphPin(EGPD_Input, TEXT(""));
	CreateRPGGraphPin(EGPD_Output, TEXT("Success"));
	CreateRPGGraphPin(EGPD_Output, TEXT("Failed"));
}
