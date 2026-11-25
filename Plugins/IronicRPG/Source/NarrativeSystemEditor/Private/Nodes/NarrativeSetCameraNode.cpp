// Copyright Ironic Studio. All Rights Reserved.

#include "Nodes/NarrativeSetCameraNode.h"
#include "Nodes/NarrativeSetCameraNodeInfo.h"
#include "Narrative/Dialogue.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Widgets/Text/STextBlock.h"

namespace NarrativeSetCamera
{
	FText Describe(const UNarrativeSetCameraNode* Node)
	{
		const auto* Info = Node ? Node->GetNodeInfoAs<UNarrativeSetCameraNodeInfo>() : nullptr;
		if (!Info) { return FText::GetEmpty(); }
		const FDialogueCameraShot& Shot = Info->CameraShot;
		if (Shot.Mode == EDialogueCameraMode::SceneCamera)
		{
			return FText::Format(NSLOCTEXT("NarrativeEditor", "SetSceneCameraSummary", "Scene Camera: {0}"),
				Shot.CameraTag.IsValid() ? FText::FromName(Shot.CameraTag.GetTagName()) : NSLOCTEXT("NarrativeEditor", "NoCameraTag", "None"));
		}
		if (Shot.Mode == EDialogueCameraMode::Actor)
		{
			if (Shot.Target == EDialogueCameraTarget::Player) { return NSLOCTEXT("NarrativeEditor", "SetPlayerCameraSummary", "Actor: Player"); }
			if (Shot.Target == EDialogueCameraTarget::Speaker)
			{
				const UBlueprint* Blueprint = FBlueprintEditorUtils::FindBlueprintForNode(Node);
				const UDialogue* Definition = Blueprint && Blueprint->GeneratedClass ? Blueprint->GeneratedClass->GetDefaultObject<UDialogue>() : nullptr;
				if (Definition)
				{
					for (const FSpeakerData& Speaker : Definition->Speakers)
					{
						if (Speaker.SpeakerGuid != Shot.SpeakerGuid) { continue; }
						const FText Name = Speaker.SpeakerSource == ESpeakerSource::CharacterId ?
							FText::FromString(Speaker.SpeakerId.ToString()) : Speaker.SpeakerName;
						return FText::Format(NSLOCTEXT("NarrativeEditor", "SetSpeakerCameraSummary", "Actor: {0}"), Name);
					}
				}
				return NSLOCTEXT("NarrativeEditor", "MissingCameraSpeaker", "Actor: None / Missing Speaker");
			}
		}
		return NSLOCTEXT("NarrativeEditor", "InvalidSetCameraShot", "Choose a scene camera, player, or specific speaker.");
	}
}

class SNarrativeSetCameraGraphNode : public SNarrativeGraphNodeBase
{
public:
	SLATE_BEGIN_ARGS(SNarrativeSetCameraGraphNode) {}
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
		const TWeakObjectPtr<UNarrativeSetCameraNode> Node = Cast<UNarrativeSetCameraNode>(GraphNode);
		return SNew(SVerticalBox)
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 2)
			[
				SNew(STextBlock).Text_Lambda([Node]() { return NarrativeSetCamera::Describe(Node.Get()); })
				.Font(FSlateFontInfo(FCoreStyle::GetDefaultFont(), 12, "Bold")).WrapTextAt(260.0f)
			]
			+ SVerticalBox::Slot().AutoHeight().Padding(0, 2)
			[
				SNew(STextBlock).Text(NSLOCTEXT("NarrativeEditor", "SetCameraHint",
					"Focused only. Continues immediately.\nUse KeepCurrent on following dialogue/options to retain this shot."))
				.WrapTextAt(260.0f).TextStyle(FAppStyle::Get(), "SmallText")
			];
	}
};

TSharedPtr<SGraphNode> UNarrativeSetCameraNode::CreateVisualWidget()
{
	return SNew(SNarrativeSetCameraGraphNode, this);
}

void UNarrativeSetCameraNode::AllocateDefaultPins()
{
	SetNodeInfoObject(NewObject<UNarrativeSetCameraNodeInfo>(this));
	CreateRPGGraphPin(EGPD_Input, TEXT(""));
	CreateRPGGraphPin(EGPD_Output, TEXT(""));
}
