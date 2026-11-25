// Copyright Ironic Studio. All Rights Reserved.

#include "NarrativeGraphSchema.h"

#include "Kismet2/BlueprintEditorUtils.h"
#include "Narrative/Dialogue.h"
#include "Nodes/NarrativeBranchNode.h"
#include "Nodes/NarrativeCutsceneNode.h"
#include "Nodes/NarrativeDialogueNode.h"
#include "Nodes/NarrativeDialogueNodeInfo.h"
#include "Nodes/NarrativeGraphNodeBase.h"
#include "Nodes/NarrativeNodeKnot.h"
#include "Nodes/NarrativePlayerOptionsNode.h"
#include "Nodes/NarrativeSetVariablesNode.h"
#include "Nodes/NarrativeInteractionModeNode.h"
#include "Nodes/NarrativeSetCameraNode.h"
#include "Nodes/NarrativeMoveSpeakerNode.h"
#include "Nodes/NarrativeGrantQuestNode.h"
#include "Nodes/NarrativeFadeNode.h"
#include "Nodes/NarrativeQTENode.h"
#include "Nodes/NarrativeShowUINode.h"
#include "Nodes/NarrativeStartGraphNode.h"
#include "Nodes/NarrativeConditionalStartNode.h"

void UNarrativeGraphSchema::GetGraphContextActions(FGraphContextMenuBuilder& ContextMenuBuilder) const
{
    UBlueprint* Blueprint = FBlueprintEditorUtils::FindBlueprintForGraph(ContextMenuBuilder.CurrentGraph);
    if (!Blueprint || !Blueprint->GeneratedClass)
    {
        return;
    }

    UDialogue* Dialogue = Cast<UDialogue>(Blueprint->GeneratedClass->GetDefaultObject());
    if (!Dialogue)
    {
        return;
    }

    Dialogue->EnsureSpeakerGuids();
    ContextMenuBuilder.AddAction(MakeShareable(new FNewNodeAction(
        NSLOCTEXT("NarrativeEditor", "StartCategory", "Start"),
        NSLOCTEXT("NarrativeEditor", "AddConditionalStart", "Conditional Start"),
        NSLOCTEXT("NarrativeEditor", "AddConditionalStartTip", "Add a named entry and configure its conditions and Auto priority in Details."),
        UNarrativeConditionalStartNode::StaticClass()
    )));
    ContextMenuBuilder.AddAction(MakeShareable(new FNewNodeAction(
        NSLOCTEXT("NarrativeEditor", "PresentationNodeCategory", "Presentation Nodes"),
        NSLOCTEXT("NarrativeEditor", "AddShowUI", "Show UI"),
        NSLOCTEXT("NarrativeEditor", "AddShowUITip",
            "Show an interactive NarrativePresentationWidget and wait for its Complete Presentation call."
            "\nSelect Widget Class, optional content data/tag and UI layer in Details. Uses UIComponent input in either interaction mode."
            "\nWidget Blueprint controls animations and when confirmation is allowed. Cancel ends the dialogue when enabled."
            "\nDouble-click to create a completion notification. Disabling bypasses this node without opening a page."),
        UNarrativeShowUINode::StaticClass()
    )));
    const auto GenericAction = MakeShared<FNewNodeAction>(
        NSLOCTEXT("NarrativeEditor", "DialogueNodeCategory", "Dialogue Nodes"),
        NSLOCTEXT("NarrativeEditor", "AddDialogueAnimation", "Dialogue / Animation (No Speaker)"),
        NSLOCTEXT("NarrativeEditor", "AddDialogueAnimationTooltip",
            "Create the same Dialogue node without a predefined speaker. Dialogue Line is optional. "
            "Use Animation > Target to animate the player or an explicitly bound speaker; wait for completion by default."),
        UNarrativeDialogueNode::StaticClass());
    GenericAction->SpeakerData.SpeakerSource = ESpeakerSource::LiteralName;
    ContextMenuBuilder.AddAction(GenericAction);
    for (const FSpeakerData& Data : Dialogue->Speakers)
    {
        const FText DisplayName = Data.GetSpeakerDisplayName();

        TSharedPtr<FNewNodeAction> NewNodeAction = MakeShareable(new FNewNodeAction(
            NSLOCTEXT("NarrativeEditor", "DialogueNodeCategory", "Dialogue Nodes"),
            FText::Format(
                NSLOCTEXT("NarrativeEditor", "AddNarrativeNode", "Present Dialogue: {0}"),
                DisplayName
            ),
            FText::Format(
                NSLOCTEXT("NarrativeEditor", "AddDialogueNodeTooltip",
                    "Present an optional line and/or play a character montage for {0}. Animation is configured independently of Dialogue Line."
                    "\nAn animation-only node needs no text or dialogue UI. Waiting joins line advance with actual animation completion;"
                    " disable Wait For Completion to let the montage continue across nodes until the dialogue ends."),
                DisplayName
            ),
            UNarrativeDialogueNode::StaticClass()
        ));

        NewNodeAction->SpeakerData = Data;
        ContextMenuBuilder.AddAction(NewNodeAction);
    }

    ContextMenuBuilder.AddAction(MakeShareable(new FNewNodeAction(
        NSLOCTEXT("NarrativeEditor", "DialogueNodeCategory", "Dialogue Nodes"),
        NSLOCTEXT("NarrativeEditor", "AddPlayerOptionsNode", "Present Player Options"),
        NSLOCTEXT("NarrativeEditor", "AddPlayerOptionsNodeTooltip",
            "Display player choices and follow the selected option's output. Configure option text, conditions, and display rules in Details."
            "\nAlways wait for player selection, even in Auto. FreeMovement temporarily uses Focused mode for the choice."),
        UNarrativePlayerOptionsNode::StaticClass()
    )));

    ContextMenuBuilder.AddAction(MakeShareable(new FNewNodeAction(
        NSLOCTEXT("NarrativeEditor", "PresentationNodeCategory", "Presentation Nodes"),
        NSLOCTEXT("NarrativeEditor", "AddCutsceneNode", "Play Cutscene"),
        NSLOCTEXT("NarrativeEditor", "AddCutsceneNodeTooltip",
            "Play the assigned Level Sequence. Select Start Mark ID, or leave it empty to start at the beginning. "
            "Native LS marks can jump immediately when reached."
            "\nUse an End mark jumping to a distinct Start mark to loop. Mark notifications advance the Graph once; stopping cancels this dialogue."
            "\nRequires Focused mode. Add Set Interaction Mode before this node when entering from FreeMovement."),
        UNarrativeCutsceneNode::StaticClass()
    )));

    ContextMenuBuilder.AddAction(MakeShareable(new FNewNodeAction(
        NSLOCTEXT("NarrativeEditor", "PresentationNodeCategory", "Presentation Nodes"),
        NSLOCTEXT("NarrativeEditor", "AddQTE", "Wait for QTE Input"),
        NSLOCTEXT("NarrativeEditor", "AddQTETip",
            "Complete Press, Mash or Hold using Time Limit, a Sequence Mark Window, or Until Resolved (no deadline)."
            " Success uses output 0; timeout, depleted progress or wrong input uses Failed."
            " Until Resolved preserves progress across background Sequence loops."
            "\nMash gains progress per fresh press, supports opposition decay, and can succeed at its threshold or be judged at the deadline."
            "\nHold uses the window clock and can reset or retain progress on release."
            " Requires Focused mode, the player's RPG ASC and QTE Input Settings on NarrativeComponent. Auto still waits for input."
            "\nSequence Mark Window requires its matching retained LS and KeepCurrent. Disabling this node follows Success without a QTE result."),
        UNarrativeQTENode::StaticClass()
    )));

    ContextMenuBuilder.AddAction(MakeShareable(new FNewNodeAction(
        NSLOCTEXT("NarrativeEditor", "FlowNodeCategory", "Flow Nodes"),
        NSLOCTEXT("NarrativeEditor", "AddBranchNode", "Branch on Condition"),
        NSLOCTEXT("NarrativeEditor", "AddBranchNodeTooltip",
            "Evaluate a condition and follow True or False immediately. Choose a condition object or Blueprint function in Details."
            "\nIn Blueprint function mode, double-click the node to create or edit its condition function."),
        UNarrativeBranchNode::StaticClass()
    )));

    ContextMenuBuilder.AddAction(MakeShareable(new FNewNodeAction(
        NSLOCTEXT("NarrativeEditor", "GameLogicNodeCategory", "Game Logic Nodes"),
        NSLOCTEXT("NarrativeEditor", "AddSetVariablesNode", "Set Dialogue Variables"),
        NSLOCTEXT("NarrativeEditor", "AddSetVariablesTooltip",
            "Assign values to variables on the current Dialogue instance, then continue immediately. Configure variable names and values in Details."
            "\nChanges apply only to this playback instance; they do not modify the Dialogue asset or save automatically."),
        UNarrativeSetVariablesNode::StaticClass()
    )));

    ContextMenuBuilder.AddAction(MakeShareable(new FNewNodeAction(
        NSLOCTEXT("NarrativeEditor", "GameLogicNodeCategory", "Game Logic Nodes"),
        NSLOCTEXT("NarrativeEditor", "AddGrantQuestNode", "Grant Quest"),
        NSLOCTEXT("NarrativeEditor", "AddGrantQuestTooltip",
            "Accept a registered quest for the current player after checking its prerequisites. Select the Quest ID in Details."
            "\nWaits for acceptance, then follows Accepted or Failed. A rejected request with no Failed connection ends the dialogue as Failed."),
        UNarrativeGrantQuestNode::StaticClass()
    )));

    ContextMenuBuilder.AddAction(MakeShareable(new FNewNodeAction(
        NSLOCTEXT("NarrativeEditor", "PresentationNodeCategory", "Presentation Nodes"),
        NSLOCTEXT("NarrativeEditor", "AddInteractionModeNode", "Set Interaction Mode"),
        NSLOCTEXT("NarrativeEditor", "AddInteractionModeNodeTooltip",
            "Set the mode for subsequent nodes. Focused requests UI control; "
            "FreeMovement uses Auto without taking over movement or the gameplay camera."
            "\nThe mode lasts until changed. Actors are not repositioned and the current line is not replayed."),
        UNarrativeInteractionModeNode::StaticClass()
    )));

    ContextMenuBuilder.AddAction(MakeShareable(new FNewNodeAction(
        NSLOCTEXT("NarrativeEditor", "PresentationNodeCategory", "Presentation Nodes"),
        NSLOCTEXT("NarrativeEditor", "AddSetCameraNode", "Set Camera"),
        NSLOCTEXT("NarrativeEditor", "AddSetCameraTooltip",
            "Apply a scene camera tag or frame the player/specified speaker, then continue without waiting for blending."
            "\nRequires Focused mode. Enable the component's dialogue camera; following dialogue/options should use KeepCurrent to retain the shot."),
        UNarrativeSetCameraNode::StaticClass()
    )));

    ContextMenuBuilder.AddAction(MakeShareable(new FNewNodeAction(
        NSLOCTEXT("NarrativeEditor", "PresentationNodeCategory", "Presentation Nodes"),
        NSLOCTEXT("NarrativeEditor", "AddMoveSpeakerNode", "Move Speaker"),
        NSLOCTEXT("NarrativeEditor", "AddMoveSpeakerTooltip",
            "Move a bound AI-controlled speaker to a named dialogue point using navigation. Waits for arrival or failure."
            "\nSet the speaker and the point name from the Dialogue Trigger in Details."),
        UNarrativeMoveSpeakerNode::StaticClass()
    )));

    ContextMenuBuilder.AddAction(MakeShareable(new FNewNodeAction(
        NSLOCTEXT("NarrativeEditor", "PresentationNodeCategory", "Presentation Nodes"),
        NSLOCTEXT("NarrativeEditor", "AddFadeOutNode", "Fade Out"),
        NSLOCTEXT("NarrativeEditor", "AddFadeOutTooltip",
            "Cover the screen using a solid color, UI material, or DialogueTransitionWidget, then hold the covered state."
            "\nWaits by default. Configure the style override, material timing or widget speed in Details."
            "\nThe overlay is released when this dialogue ends unless its ownership is explicitly transferred."),
        UNarrativeFadeOutNode::StaticClass()
    )));

    ContextMenuBuilder.AddAction(MakeShareable(new FNewNodeAction(
        NSLOCTEXT("NarrativeEditor", "PresentationNodeCategory", "Presentation Nodes"),
        NSLOCTEXT("NarrativeEditor", "AddFadeInNode", "Fade In"),
        NSLOCTEXT("NarrativeEditor", "AddFadeInTooltip",
            "Reveal the screen and remove the transition overlay when playback finishes. Reuses a held overlay's style and parameters."
            "\nWithout a held overlay, starts fully covered using the component default or this node's style."
            "\nWorks in Focused and FreeMovement without changing input mode or pausing the game."),
        UNarrativeFadeInNode::StaticClass()
    )));

    ContextMenuBuilder.AddAction(MakeShareable(new FNewNodeAction(
        FText(),
        NSLOCTEXT("NarrativeEditor", "AddRerouteNode", "Reroute"),
        NSLOCTEXT("NarrativeEditor", "AddRerouteNodeTooltip",
            "Route a connection through an extra control point to organize the graph. Connect both its input and output."
            "\nDoes not add dialogue, evaluate logic, or change the execution order."),
        UNarrativeNodeKnot::StaticClass()
    )));
}

void UNarrativeGraphSchema::CreateDefaultNodesForGraph(UEdGraph& Graph) const
{
    UNarrativeStartGraphNode* StartNode = NewObject<UNarrativeStartGraphNode>(&Graph, NAME_None, RF_Transactional);
    if (!StartNode)
    {
        return;
    }

    StartNode->CreateNewGuid();
    StartNode->NodePosX = 0;
    StartNode->NodePosY = 0;
    StartNode->AllocateDefaultPins();

    Graph.AddNode(StartNode, true, true);
    Graph.Modify();
}

TSubclassOf<URPGGraphNodeKnot> UNarrativeGraphSchema::GetKnotNodeClass() const
{
    return UNarrativeNodeKnot::StaticClass();
}

void FNewNodeAction::PostNodeCreated(UEdGraphNode* NewNode)
{
    UNarrativeGraphNodeBase* NarrativeNode = Cast<UNarrativeGraphNodeBase>(NewNode);
    if (!NarrativeNode)
    {
        return;
    }

    if (UNarrativeDialogueNodeInfo* DialogueNodeInfo = NarrativeNode->GetNodeInfoAs<UNarrativeDialogueNodeInfo>())
    {
        DialogueNodeInfo->Modify();
        DialogueNodeInfo->SpeakerGuid = SpeakerData.SpeakerGuid;
        DialogueNodeInfo->SpeakerName = SpeakerData.GetSpeakerDisplayName();
    }
}

bool UNarrativeGraphSchema::SupportsNodeClass(const UClass* NodeClass) const
{
    return NodeClass && (NodeClass->IsChildOf(UNarrativeGraphNodeBase::StaticClass()) || NodeClass->IsChildOf(UNarrativeNodeKnot::StaticClass()));
}
