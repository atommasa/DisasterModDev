// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "BlueprintEditor.h"
#include "SGraphPanel.h"

class URPGGraphNodeBase;
class UEdGraphSchema;
class IDetailsView;

// Shared Blueprint graph host. Domain adapters supply graph identity, payload presentation and compilation.
class RPGGRAPHEDITOR_API FRPGGraphAssetEditor : public FBlueprintEditor
{
public:
	void InitBlueprintEditor(const EToolkitMode::Type Mode, const TSharedPtr<IToolkitHost>& Host,
		const TArray<UBlueprint*>& Blueprints, bool bDefaults);
	virtual void LoadEditorSettings() override {}
	virtual void OnClose() override;
	virtual void OnGraphEditorFocused(const TSharedRef<SGraphEditor>& GraphEditor) override;
	virtual void FocusInspectorOnGraphSelection(const TSet<UObject*>& Selection, bool bForceRefresh = false) override;
	virtual void OnSelectedNodesChangedImpl(const TSet<UObject*>& Selection) override;
	virtual void OnFinishedChangingProperties(const FPropertyChangedEvent& Event) override;
	virtual void PostUndo(bool bSuccess) override;
	virtual void PostRedo(bool bSuccess) override;

	UEdGraph* GetWorkingGraph() const { return WorkingGraph.Get(); }
	FGraphPanelSelectionSet GetSelectedNodes() const;
	void SetWorkingGraphUI(TSharedPtr<SGraphEditor> GraphEditor);
	void SetSelectedNodeDetailView(TSharedPtr<IDetailsView> View) { SelectedNodeDetails = View; }
	TSharedRef<SGraphEditor> CreateWorkingGraphWidget();
	TSharedRef<SWidget> CreateGraphPropertiesWidget();
	void OnGraphSelectionChanged(const FGraphPanelSelectionSet& Selection);
	TSharedPtr<FUICommandList> GetCommandList() const { return GraphCommands; }
	virtual void CreateGraphEditorCommands();

	void DeleteSelectedNodes();
	bool CanDeleteNodes() const;
	void CutSelectedNodes();
	bool CanCutNodes() const;
	void DeleteSelectedDuplicatableNodes();
	void CopySelectedNodes();
	bool CanCopyNodes() const;
	void DuplicateNodes();
	bool CanDuplicateNodes() const;
	void PasteNodes();
	using FBlueprintEditor::PasteNodesHere;
	virtual void PasteNodesHere(UEdGraph* Graph, const FVector2f& Location) override;
	void PasteNodesHere(const FVector2D& Location);
	bool CanPasteNodes() const;
	void Undo();
	void Redo();
	bool CanUndo();
	bool CanRedo();

	UObject* GetClassDefaultsObject() const;
	UBlueprint* GetSharedEventBlueprint() { return GetBlueprintObj(); }
	UEdGraph* GetOrCreateSharedEventGraph();
	void OpenEventGraph();
	void OnWorkingAssetPreSave(const FEdGraphEditAction& Action);

protected:
	virtual FName GetMainGraphName() const = 0;
	virtual FName GetEventGraphName() const = 0;
	virtual TSubclassOf<UEdGraphSchema> GetMainGraphSchema() const = 0;
	virtual void OnGraphAssetOpened() {}
	virtual void OnGraphAssetClosing() {}
	virtual void UpdateWorkingAssetFromGraph() {}
	virtual UObject* GetNodeDetailsObject(UEdGraphNode* Node) const;
	virtual bool CanPasteDomainText(const FString& Text) const { return false; }
	virtual void PasteDomainText(UEdGraph* Graph, const FString& Text, const FVector2D& Location) {}
	virtual void OnGraphNodePropertiesChanged(URPGGraphNodeBase* Node);
	TSharedPtr<SGraphEditor> GetWorkingGraphUI() const { return WorkingGraphUI; }

private:
	void RefreshGraphAfterTransaction();

private:
	TWeakObjectPtr<UEdGraph> WorkingGraph;
	TSharedPtr<SGraphEditor> WorkingGraphUI;
	TSharedPtr<IDetailsView> SelectedNodeDetails;
	TSharedPtr<FUICommandList> GraphCommands;
};
