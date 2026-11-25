// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Nodes/RPGGraphNodeStyle.h"
#include "Nodes/NarrativeNodeInfo.h"

/**
 * 
 */
class NARRATIVESYSTEMEDITOR_API SNarrativeGraphNodeBase : public SRPGGraphNodeBase
{
protected:
	virtual TSharedRef<SWidget> CreateNodeNodeContentArea() override;
	virtual FLinearColor GetTitleColor() const override;
	virtual float GetTitleColorDesaturation() const override { return 0.0f; }

	UNarrativeNodeInfo* GetNarrativeNodeInfo() const;

};
