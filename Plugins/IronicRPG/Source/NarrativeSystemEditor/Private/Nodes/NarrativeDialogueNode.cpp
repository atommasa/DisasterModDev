// Copyright Ironic Studio. All Rights Reserved.


#include "Nodes/NarrativeDialogueNode.h"
#include "EdGraph/EdGraphPin.h"
#include "ToolMenu.h"
#include "Nodes/NarrativeDialogueNodeInfo.h"
#include "Widgets/Text/SRichTextBlock.h"
#include "Decorators/RPGTextDecoratorInstance.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "NarrativeEditorUtils.h"

FText UNarrativeDialogueNode::GetNodeTitle(ENodeTitleType::Type TitleType) const
{
	UNarrativeDialogueNodeInfo* DialogueNodeInfo = GetNodeInfoAs<UNarrativeDialogueNodeInfo>();
	if (!DialogueNodeInfo)
	{
		return FText::FromString(TEXT("Unknown Speaker"));
	}

	const UBlueprint* Blueprint = FBlueprintEditorUtils::FindBlueprintForNode(this);
	const UDialogue* Definition = Blueprint && Blueprint->GeneratedClass ? Cast<UDialogue>(Blueprint->GeneratedClass->GetDefaultObject()) : nullptr;
	FString SpeakerName = DialogueNodeInfo->GetSpeakerDisplayName(Definition).ToString();
	if (SpeakerName.IsEmpty()) { SpeakerName = TEXT("None"); }
	const FGuid SpeakerGuid = DialogueNodeInfo->SpeakerGuid;
	if (!SpeakerGuid.IsValid() && !DialogueNodeInfo->SpeakerName.IsEmpty())
	{
		SpeakerName += TEXT(" [Unresolved Speaker]");
	}
	else if (SpeakerGuid.IsValid() && Definition && !Definition->Speakers.ContainsByPredicate([SpeakerGuid](const FSpeakerData& Data)
	{
		return Data.SpeakerGuid == SpeakerGuid;
	}))
	{
		SpeakerName += TEXT(" [Missing Speaker]");
	}

	if (!DialogueNodeInfo->OverriddenName.IsEmpty())
	{
		SpeakerName = DialogueNodeInfo->OverriddenName.ToString() + FString::Printf(TEXT(" (%s)"), *SpeakerName);
	}

	return FText::FromString(TEXT("Speaker : ") + SpeakerName);
}

bool UNarrativeDialogueNode::SetSpeaker(FGuid SpeakerGuid)
{
	UBlueprint* Blueprint = FBlueprintEditorUtils::FindBlueprintForNode(this);
	const UDialogue* Definition = Blueprint && Blueprint->GeneratedClass ? Cast<UDialogue>(Blueprint->GeneratedClass->GetDefaultObject()) : nullptr;
	UNarrativeDialogueNodeInfo* Info = GetNodeInfoAs<UNarrativeDialogueNodeInfo>();
	if (!Definition || !Info) { return false; }
	const FSpeakerData* Speaker = Definition->Speakers.FindByPredicate([SpeakerGuid](const FSpeakerData& Data)
	{
		return Data.SpeakerGuid == SpeakerGuid;
	});
	if (SpeakerGuid.IsValid() && !Speaker) { return false; }
	const FScopedTransaction Transaction(NSLOCTEXT("Narrative", "ChangeNodeSpeaker", "Change Node Speaker"));
	Modify();
	Info->Modify();
	Info->SpeakerGuid = SpeakerGuid;
	Info->SpeakerName = Speaker ? Speaker->GetSpeakerDisplayName() : FText::GetEmpty();
	FBlueprintEditorUtils::MarkBlueprintAsModified(Blueprint);
	GetGraph()->NotifyNodeChanged(this);
	return true;
}

void UNarrativeDialogueNode::GetNodeContextMenuActions(UToolMenu* Menu, UGraphNodeContextMenuContext* Context) const
{
	FToolMenuSection& Section = Menu->AddSection(TEXT("SectionName"), FText::FromString(TEXT("Narratvie Node Actions")));

	UNarrativeDialogueNode* NodePtr = (UNarrativeDialogueNode*)this;

	Super::GetNodeContextMenuActions(Menu, Context);
}

TSharedPtr<SGraphNode> UNarrativeDialogueNode::CreateVisualWidget()
{
	return SNew(SNarrativeDialogueNode, this);
}

void UNarrativeDialogueNode::AllocateDefaultPins()
{
	SetNodeInfoObject(NewObject<UNarrativeDialogueNodeInfo>(this));

	CreateRPGGraphPin(EEdGraphPinDirection::EGPD_Input, TEXT(""));
	CreateRPGGraphPin(EEdGraphPinDirection::EGPD_Output, TEXT(""));
}

FText UNarrativeDialogueNode::CreateCallableBindingComment() const
{
	return FText::FromString(TEXT("Starts before the optional line and animation. Commits when the line advances, or immediately without a line. ")
		TEXT("Finishes after the line and any waiting animation complete."));
}

void UNarrativeDialogueNode::CreateCallableBindingParameterPins(UK2Node_EditablePinBase* InNode)
{
	FNarrativeEditorUtils::CreateUserDefinedPinFor(
		InNode,
		TEXT("DialogueEventType"),
		FEdGraphPinType(
			UEdGraphSchema_K2::PC_Byte,
			NAME_None,
			StaticEnum<EDialogueEventType>(),
			EPinContainerType::None,
			false,
			FEdGraphTerminalType()
		),
		EGPD_Output
	);
}

TSharedRef<SWidget> SNarrativeDialogueNode::CreateNodeTitleWidget()
{
	return SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush("Graph.Node.TitleBackground"))
		.BorderBackgroundColor(GetTitleColor().Desaturate(GetTitleColorDesaturation()))
		.Padding(0)
		.HAlign(HAlign_Center)
		.VAlign(VAlign_Center)
		[
			SNew(SVerticalBox)

				// Title Combo Button
				+ SVerticalBox::Slot()
				.HAlign(HAlign_Center)
				.VAlign(VAlign_Center)
				.AutoHeight()
				[
					SNew(SComboButton)
						.ButtonStyle(FAppStyle::Get(), "FlatButton")
						.ContentPadding(0)
						.ForegroundColor(FSlateColor::UseForeground())
						.OnGetMenuContent(this, &SNarrativeDialogueNode::CreateTitleComboButtonMenuContent)
						.ButtonContent()
						[
							SNew(STextBlock)
								.Text_Lambda([this]() { return GraphNode->GetNodeTitle(ENodeTitleType::EditableTitle); })
								.Font(FSlateFontInfo(FCoreStyle::GetDefaultFont(), 12, "Bold"))
						]
				]

		];
}

TSharedRef<SWidget> SNarrativeDialogueNode::CreateNodeNodeCenterContent()
{
	UNarrativeDialogueNode* DialogueNode = Cast<UNarrativeDialogueNode>(GraphNode);
	if (!DialogueNode)
	{
		return SNullWidget::NullWidget;
	}

	UNarrativeDialogueNodeInfo* DialogueNodeInfo = DialogueNode->GetNodeInfoAs<UNarrativeDialogueNodeInfo>();
	if (!DialogueNodeInfo)
	{
		return SNullWidget::NullWidget;
	}

	auto GetInfo = [this]() -> const UNarrativeDialogueNodeInfo*
	{
		const auto* Node = Cast<UNarrativeDialogueNode>(GraphNode);
		return Node ? Node->GetNodeInfoAs<UNarrativeDialogueNodeInfo>() : nullptr;
	};
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0, 5))
		[
			SNew(STextBlock).Text_Lambda([GetInfo]()
			{
				const auto* Info = GetInfo();
				if (!Info) { return FText::GetEmpty(); }
				if (Info->HasDialogueLine()) { return FText::FromString(TEXT("DIALOGUE")); }
				return FText::FromString(Info->GetAnimationSettings().Montage.IsNull() ? TEXT("NO CONTENT / CONTINUE") : TEXT("ANIMATION ONLY"));
			})
			.Font(FSlateFontInfo(FCoreStyle::GetDefaultFont(), 12, "Bold"))
			.ColorAndOpacity(FLinearColor(1.0f, 0.75f, 0.05f))
		]
		+ SVerticalBox::Slot().AutoHeight()
		[
			SNew(SBox).Visibility_Lambda([GetInfo]()
			{
				const auto* Info = GetInfo();
				return Info && Info->HasDialogueLine() ? EVisibility::Visible : EVisibility::Collapsed;
			})
			[CreatePreviewTextBlock()]
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(FMargin(0, 4))
		[
			SNew(STextBlock).AutoWrapText(true).Text_Lambda([GetInfo]()
			{
				const auto* Info = GetInfo();
				if (!Info) { return FText::GetEmpty(); }
				const FDialogueAnimationSettings Settings = Info->GetAnimationSettings();
				if (Settings.Montage.IsNull()) { return FText::GetEmpty(); }
				const TCHAR* Target = Settings.Target == EDialogueAnimationTarget::Player ? TEXT("Player") :
					(Settings.Target == EDialogueAnimationTarget::Speaker ? TEXT("Selected Speaker") : TEXT("Current Speaker"));
				return FText::FromString(FString::Printf(TEXT("Animation: %s\n%s / %s"), *Settings.Montage.GetAssetName(), Target,
					Settings.bWaitForCompletion ? TEXT("Wait for completion") : TEXT("Continue without waiting")));
			})
		];
}

TSharedRef<SWidget> SNarrativeDialogueNode::CreateTitleComboButtonMenuContent()
{
	TSharedRef<SVerticalBox> ButtonList = SNew(SVerticalBox);

	if (UNarrativeDialogueNode* Node = Cast<UNarrativeDialogueNode>(GraphNode))
	{
		UBlueprint* Blueprint = FBlueprintEditorUtils::FindBlueprintForNode(Node);
		UDialogue* Dialogue = Blueprint && Blueprint->GeneratedClass ? Cast<UDialogue>(Blueprint->GeneratedClass->GetDefaultObject()) : nullptr;
		if (!Dialogue)
		{
			return SNew(SBox);
		}
		Dialogue->EnsureSpeakerGuids();
		ButtonList->AddSlot().AutoHeight()
		[
			SNew(SButton).Text(NSLOCTEXT("Narrative", "NoSpeaker", "None"))
			.OnClicked_Lambda([Node]() { Node->SetSpeaker(FGuid()); return FReply::Handled(); })
		];

		for (const FSpeakerData& Data : Dialogue->Speakers)
		{
			FText SpeakerName = Data.GetSpeakerDisplayName();

			ButtonList->AddSlot()
				.AutoHeight()
				.Padding(2)
				[
					SNew(SButton)
						.Text(SpeakerName)
						.ToolTipText(FText::FromString(Data.SpeakerGuid.ToString()))
						.OnClicked_Lambda([=]() -> FReply
							{
								Node->SetSpeaker(Data.SpeakerGuid);
								return FReply::Handled();
							})
				];
		}
	}

	return SNew(SBorder)
		.BorderImage(FAppStyle::GetBrush("Menu.Background"))
		.Padding(5)
		[
			ButtonList
		];
}

TSharedRef<SWidget> SNarrativeDialogueNode::CreatePreviewTextBlock()
{
	return SAssignNew(PreviewTextBlock, SRichTextBlock)
		.Text(this, &SNarrativeDialogueNode::GetEditableDialogueText)
		.TextStyle(FAppStyle::Get(), "NormalText")
		.AutoWrapText(true)
		.Decorators({ MakeShareable(new FRPGTextStyleDecorator()) });
}

FText SNarrativeDialogueNode::GetEditableDialogueText() const
{
	if (const UNarrativeDialogueNode* DialogueNode = Cast<UNarrativeDialogueNode>(GraphNode))
	{
		if (const UNarrativeDialogueNodeInfo* Info = Cast<UNarrativeDialogueNodeInfo>(DialogueNode->GetNarrativeNodeInfo()))
		{
			return Info->DialogueLine.DialogueText;
		}
	}

	return FText::GetEmpty();
}
