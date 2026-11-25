// Copyright Ironic Studio. All Rights Reserved.


#include "Nodes/NarrativeBranchNode.h"
#include "Nodes/NarrativeBranchNodeInfo.h"
#include "NarrativeEditorUtils.h"
#include "RPGGraphEditorUtils.h"
#include "EdGraphSchema_K2.h"
#include "K2Node_FunctionEntry.h"
#include "K2Node_FunctionResult.h"

namespace NarrativeBranchPresentation
{
	struct FConditionDisplay
	{
		FText Heading;
		FText Detail;
		bool bValid = false;
	};

	bool HasConditionSignature(const UEdGraph* Graph)
	{
		int32 Entries = 0;
		int32 Results = 0;
		for (const UEdGraphNode* Node : Graph->Nodes)
		{
			if (!IsValid(Node))
			{
				return false;
			}
			const bool bEntry = Node->IsA<UK2Node_FunctionEntry>();
			const bool bResult = Node->IsA<UK2Node_FunctionResult>();
			if (!bEntry && !bResult)
			{
				continue;
			}
			Entries += bEntry ? 1 : 0;
			Results += bResult ? 1 : 0;
			int32 DataPins = 0;
			for (const UEdGraphPin* Pin : Node->Pins)
			{
				if (!Pin || Pin->bOrphanedPin || Pin->PinType.PinCategory == UEdGraphSchema_K2::PC_Exec)
				{
					continue;
				}
				++DataPins;
				if (bEntry || Pin->Direction != EGPD_Input || Pin->PinName != UEdGraphSchema_K2::PN_ReturnValue ||
					Pin->PinType.PinCategory != UEdGraphSchema_K2::PC_Boolean || Pin->PinType.IsContainer() || Pin->PinType.bIsReference)
				{
					return false;
				}
			}
			if (bResult && DataPins != 1)
			{
				return false;
			}
		}
		return Entries == 1 && Results > 0;
	}

	FConditionDisplay GetDisplay(const UNarrativeBranchNode* Node, bool bIncludeDescription = false)
	{
		const UNarrativeBranchNodeInfo* Info = IsValid(Node) ? Node->GetNodeInfoAs<UNarrativeBranchNodeInfo>() : nullptr;
		if (!IsValid(Info))
		{
			return { NSLOCTEXT("Narrative", "MissingConditionInfo", "NO CONDITION"), FText(), false };
		}
		if (!Info->bEnabledInEditor || Info->EditorResultOverride != ENarrativeBranchPreviewResult::UseCondition)
		{
			return { FNarrativeEditorUtils::GetNodePreviewStatus(Info),
				NSLOCTEXT("Narrative", "ConditionPreviewDetail", "Original condition preserved; packaged games use normal execution."), true };
		}
		if (Info->ImplementationType == EConditionImplementationType::CIT_ConditionFunction)
		{
			// Inspect the current authored graph; the generated class may still contain a deleted or stale function.
			const FName BindingName = static_cast<const UNarrativeGraphNodeBase*>(Node)->CreateCallableBindingName();
			UBlueprint* Blueprint = Node->GetGraph() ? Node->GetNarrativeAsset() : nullptr;
			UEdGraph* Function = FRPGGraphEditorUtils::FindFunctionGraphByName(Blueprint, BindingName);
			if (!Function)
			{
				return { NSLOCTEXT("Narrative", "MissingConditionFunction", "NO CONDITION - BLUEPRINT FUNCTION"),
					NSLOCTEXT("Narrative", "MissingConditionFunctionDetail", "Create this node's Blueprint condition function."), false };
			}
			if (!HasConditionSignature(Function))
			{
				return { NSLOCTEXT("Narrative", "InvalidConditionFunction", "INVALID CONDITION - BLUEPRINT FUNCTION"),
					NSLOCTEXT("Narrative", "InvalidConditionFunctionDetail", "Expected no inputs and one Boolean Return Value."), false };
			}
			return { NSLOCTEXT("Narrative", "ValidConditionFunction", "CONDITION - BLUEPRINT FUNCTION"), FText::FromName(BindingName), true };
		}
		if (Info->ImplementationType == EConditionImplementationType::CIT_ConditionObject)
		{
			if (!IsValid(Info->Condition) || Info->Condition->GetClass()->HasAnyClassFlags(CLASS_Abstract))
			{
				return { NSLOCTEXT("Narrative", "MissingConditionObject", "NO CONDITION - CONDITION OBJECT"),
					NSLOCTEXT("Narrative", "MissingConditionObjectDetail", "Assign a condition object."), false };
			}
			const FText ClassName = Info->Condition->GetClass()->GetDisplayNameText();
			FText Description = bIncludeDescription ? Info->Condition->GetConditionText(Info->bInverse) : FText();
			if (Description.IsEmpty())
			{
				Description = Info->bInverse ? FText::Format(NSLOCTEXT("Narrative", "InverseConditionClass", "NOT {0}"), ClassName) : ClassName;
			}
			return { NSLOCTEXT("Narrative", "ValidConditionObject", "CONDITION - CONDITION OBJECT"), Description, true };
		}
		return { NSLOCTEXT("Narrative", "UnknownConditionMode", "INVALID CONDITION"), FText(), false };
	}
}

TSharedPtr<SGraphNode> UNarrativeBranchNode::CreateVisualWidget()
{
	return SNew(SNarrativeBranchNode, this);
}

void UNarrativeBranchNode::AllocateDefaultPins()
{
	SetNodeInfoObject(NewObject<UNarrativeBranchNodeInfo>(this));
	
	CreateRPGGraphPin(EEdGraphPinDirection::EGPD_Input, TEXT(""));
	CreateRPGGraphPin(EEdGraphPinDirection::EGPD_Output, TEXT("True"));
	CreateRPGGraphPin(EEdGraphPinDirection::EGPD_Output, TEXT("False"));
}

bool UNarrativeBranchNode::CanCreateCallableBinding() const
{
	UNarrativeBranchNodeInfo* BranchNodeInfo = GetNodeInfoAs<UNarrativeBranchNodeInfo>();
	if (!BranchNodeInfo)
	{
		return false;
	}

	return BranchNodeInfo->ImplementationType == EConditionImplementationType::CIT_ConditionFunction && Super::CanCreateCallableBinding();
}

UFunction* UNarrativeBranchNode::GetFunctionAsSignature() const
{
	return GetNarrativeNodeInfo()->FindFunctionChecked(GET_FUNCTION_NAME_CHECKED(UNarrativeBranchNodeInfo, IsConditionMet));
}

FName UNarrativeBranchNode::CreateCallableBindingName() const
{
	return FName(*FString::Printf(TEXT("IsConditionMet_%s"), *NodeGuid.ToString()));
}

FText UNarrativeBranchNode::CreateCallableBindingComment() const
{
	return FText::FromString(TEXT("Define your own condition logic in this function."));
}

TSharedRef<SWidget> SNarrativeBranchNode::CreateNodeNodeCenterContent()
{
	const TWeakObjectPtr<UNarrativeBranchNode> BranchNode = Cast<UNarrativeBranchNode>(GraphNode);
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot()
		.AutoHeight()
		.Padding(FMargin(0, 5, 0, 5))
		[
			SNew(STextBlock)
				.Text_Lambda([BranchNode]() { return NarrativeBranchPresentation::GetDisplay(BranchNode.Get()).Heading; })
				.TextStyle(FAppStyle::Get(), "NormalText")
				.Font(FSlateFontInfo(FCoreStyle::GetDefaultFont(), 12, "Bold"))
				.ColorAndOpacity_Lambda([BranchNode]()
				{
					return FSlateColor(NarrativeBranchPresentation::GetDisplay(BranchNode.Get()).bValid ?
						FLinearColor(1.0f, 0.75f, 0.05f, 1.0f) : FLinearColor(1.0f, 0.05f, 0.05f, 1.0f));
				})
		]

		+ SVerticalBox::Slot()
		.AutoHeight()
		.FillContentHeight(50)
		[
			SNew(STextBlock)
				.Text_Lambda([BranchNode]() { return NarrativeBranchPresentation::GetDisplay(BranchNode.Get(), true).Detail; })
				.WrapTextAt(300.0f)
				.Font(FSlateFontInfo(FCoreStyle::GetDefaultFont(), 10, "Bold"))
		];
}
