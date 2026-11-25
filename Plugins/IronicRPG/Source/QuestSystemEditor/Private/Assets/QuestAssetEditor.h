// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "Assets/RPGGraphAssetEditor.h"

class FQuestAssetEditor : public FRPGGraphAssetEditor
{
public:
	virtual FName GetToolkitFName() const override { return TEXT("QuestAssetEditor"); }
	virtual FText GetBaseToolkitName() const override { return NSLOCTEXT("QuestEditor", "ToolkitName", "Quest"); }
	virtual FString GetWorldCentricTabPrefix() const override { return TEXT("Quest"); }
	virtual FLinearColor GetWorldCentricTabColorScale() const override { return FLinearColor(0.12f, 0.45f, 0.3f); }

protected:
	virtual FName GetMainGraphName() const override;
	virtual FName GetEventGraphName() const override;
	virtual TSubclassOf<UEdGraphSchema> GetMainGraphSchema() const override;
	virtual void OnGraphAssetOpened() override;
};
