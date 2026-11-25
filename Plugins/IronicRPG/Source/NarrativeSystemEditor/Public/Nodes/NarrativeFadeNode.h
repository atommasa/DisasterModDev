// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "Nodes/NarrativeGraphNodeBase.h"
#include "Transitions/ScreenTransitionTypes.h"
#include "NarrativeFadeNode.generated.h"

UCLASS(Abstract)
class NARRATIVESYSTEMEDITOR_API UNarrativeFadeNode : public UNarrativeGraphNodeBase
{
	GENERATED_BODY()

public:
	virtual TSharedPtr<SGraphNode> CreateVisualWidget() override;
	virtual void AllocateDefaultPins() override;
	virtual EScreenTransitionDirection GetFadeDirection() const { return EScreenTransitionDirection::FadeOut; }
};

UCLASS()
class NARRATIVESYSTEMEDITOR_API UNarrativeFadeOutNode : public UNarrativeFadeNode
{
	GENERATED_BODY()

public:
	virtual FText GetNodeTitle(ENodeTitleType::Type) const override { return NSLOCTEXT("NarrativeEditor", "FadeOutTitle", "Fade Out"); }
};

UCLASS()
class NARRATIVESYSTEMEDITOR_API UNarrativeFadeInNode : public UNarrativeFadeNode
{
	GENERATED_BODY()

public:
	virtual FText GetNodeTitle(ENodeTitleType::Type) const override { return NSLOCTEXT("NarrativeEditor", "FadeInTitle", "Fade In"); }
	virtual EScreenTransitionDirection GetFadeDirection() const override { return EScreenTransitionDirection::FadeIn; }
};
