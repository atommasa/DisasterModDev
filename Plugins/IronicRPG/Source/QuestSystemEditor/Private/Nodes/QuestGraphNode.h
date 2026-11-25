// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "Nodes/RPGGraphNodeBase.h"
#include "QuestNodeInfo.h"
#include "QuestGraphNode.generated.h"

UCLASS(Abstract)
class UQuestGraphNode : public URPGGraphNodeBase
{
	GENERATED_BODY()

public:
	virtual EQuestNodeType GetQuestNodeType() const PURE_VIRTUAL(UQuestGraphNode::GetQuestNodeType, return EQuestNodeType::Start;);
	virtual UEdGraphPin* CreateRPGGraphPin(EEdGraphPinDirection Direction, FName Name) override;
	virtual TSharedPtr<SGraphNode> CreateVisualWidget() override;
};

UCLASS()
class UQuestStartGraphNode : public UQuestGraphNode
{
	GENERATED_BODY()

public:
	virtual EQuestNodeType GetQuestNodeType() const override { return EQuestNodeType::Start; }
	virtual void AllocateDefaultPins() override;
	virtual bool CanUserDeleteNode() const override { return false; }
	virtual bool CanDuplicateNode() const override { return false; }
	virtual FText GetNodeTitle(ENodeTitleType::Type) const override { return NSLOCTEXT("QuestEditor", "StartTitle", "Quest Start"); }
};

UCLASS()
class UQuestEndGraphNode : public UQuestGraphNode
{
	GENERATED_BODY()

public:
	virtual EQuestNodeType GetQuestNodeType() const override { return EQuestNodeType::End; }
	virtual void AllocateDefaultPins() override;
	virtual void PostLoad() override;
	virtual FText GetNodeTitle(ENodeTitleType::Type) const override { return NSLOCTEXT("QuestEditor", "EndTitle", "Quest End"); }
};

UCLASS()
class UQuestObjectiveGroupGraphNode : public UQuestGraphNode
{
	GENERATED_BODY()

public:
	virtual EQuestNodeType GetQuestNodeType() const override { return EQuestNodeType::ObjectiveGroup; }
	virtual void AllocateDefaultPins() override;
	virtual void PostPasteNode() override;
	virtual FText GetNodeTitle(ENodeTitleType::Type) const override { return NSLOCTEXT("QuestEditor", "GroupTitle", "Objective Group"); }
};

UCLASS()
class UQuestPlayDialogueGraphNode : public UQuestGraphNode
{
	GENERATED_BODY()

public:
	virtual EQuestNodeType GetQuestNodeType() const override { return EQuestNodeType::PlayDialogue; }
	virtual void AllocateDefaultPins() override;
	virtual FText GetNodeTitle(ENodeTitleType::Type) const override { return NSLOCTEXT("QuestEditor", "PlayDialogueTitle", "Play Dialogue"); }
};
