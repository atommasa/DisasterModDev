// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "Assets/RPGGraphAssetEditor.h"

class UNarrativeBlueprintBase;

class NarrativeAssetEditorApp : public FRPGGraphAssetEditor
{
public:
	virtual FName GetToolkitFName() const override { return TEXT("NarrativeAssetEditorApp"); }
	virtual FText GetBaseToolkitName() const override { return FText::FromString(TEXT("NarrativeAssetEditorApp")); }
	virtual FString GetWorldCentricTabPrefix() const override { return TEXT("NarrativeAssetEditorApp"); }
	virtual FLinearColor GetWorldCentricTabColorScale() const override { return FLinearColor(0.3f, 0.2f, 0.5f); }
	virtual FString GetDocumentationLink() const override { return TEXT("https://github.com/atommasa"); }
	UNarrativeBlueprintBase* GetNarrativeAsset() const;
	void PasteDialogueTextAsNodes(UEdGraph* Graph, const FString& Text, const FVector2D& Location) const;

protected:
	virtual FName GetMainGraphName() const override;
	virtual FName GetEventGraphName() const override;
	virtual TSubclassOf<UEdGraphSchema> GetMainGraphSchema() const override;
	virtual void OnGraphAssetOpened() override;
	virtual void OnGraphAssetClosing() override;
	virtual void UpdateWorkingAssetFromGraph() override;
	virtual UObject* GetNodeDetailsObject(UEdGraphNode* Node) const override;
	virtual bool CanPasteDomainText(const FString& Text) const override;
	virtual void PasteDomainText(UEdGraph* Graph, const FString& Text, const FVector2D& Location) override;
	virtual void OnGraphNodePropertiesChanged(URPGGraphNodeBase* Node) override;
};
