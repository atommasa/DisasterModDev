// Copyright Ironic Studio. All Rights Reserved.
#include "Assets/RPGGraphAssetEditor.h"
#include "Nodes/RPGGraphNodeBase.h"
#include "Nodes/RPGGraphNodeKnot.h"
#include "RPGGraphEditorUtils.h"
#include "GraphEditor.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Framework/Commands/GenericCommands.h"
#include "HAL/PlatformApplicationMisc.h"
#include "EdGraphUtilities.h"
#include "Editor/Transactor.h"
#include "SKismetInspector.h"
#include "IDetailsView.h"
#include "PropertyEditorModule.h"

void FRPGGraphAssetEditor::InitBlueprintEditor(const EToolkitMode::Type Mode, const TSharedPtr<IToolkitHost>& Host,
	const TArray<UBlueprint*>& Blueprints, bool bDefaults)
{
	FBlueprintEditor::InitBlueprintEditor(Mode, Host, Blueprints, bDefaults);
	if (!GetBlueprintObj()) { return; }
	CreateGraphEditorCommands();
	OnGraphAssetOpened();
	UBlueprint* Blueprint = GetBlueprintObj();
	WorkingGraph = FRPGGraphEditorUtils::GetGraphByName(Blueprint, GetMainGraphName());
	if (!WorkingGraph.IsValid())
	{
		UEdGraph* Graph = FBlueprintEditorUtils::CreateNewGraph(Blueprint, GetMainGraphName(), UEdGraph::StaticClass(), GetMainGraphSchema());
		Graph->bAllowDeletion = false;
		Graph->bAllowRenaming = false;
		FBlueprintEditorUtils::AddUbergraphPage(Blueprint, Graph);
		Blueprint->LastEditedDocuments.AddUnique(Graph);
		Graph->GetSchema()->CreateDefaultNodesForGraph(*Graph);
		WorkingGraph = Graph;
		FKismetEditorUtilities::BringKismetToFocusAttentionOnObject(Graph);
	}
}

void FRPGGraphAssetEditor::OnClose()
{
	OnGraphAssetClosing();
	FBlueprintEditor::OnClose();
}

void FRPGGraphAssetEditor::SetWorkingGraphUI(TSharedPtr<SGraphEditor> GraphEditor)
{
	WorkingGraphUI = GraphEditor;
	if (!WorkingGraph.IsValid() && GraphEditor) { WorkingGraph = GraphEditor->GetCurrentGraph(); }
}

void FRPGGraphAssetEditor::OnGraphEditorFocused(const TSharedRef<SGraphEditor>& GraphEditor)
{
	FBlueprintEditor::OnGraphEditorFocused(GraphEditor);
	if (GraphEditor->GetCurrentGraph() && GraphEditor->GetCurrentGraph()->GetFName() == GetMainGraphName())
	{ WorkingGraph = GraphEditor->GetCurrentGraph(); WorkingGraphUI = GraphEditor; }
}

FGraphPanelSelectionSet FRPGGraphAssetEditor::GetSelectedNodes() const
{
	const auto Focused = FocusedGraphEdPtr.Pin();
	return Focused ? Focused->GetSelectedNodes() : (WorkingGraphUI ? WorkingGraphUI->GetSelectedNodes() : FGraphPanelSelectionSet());
}

void FRPGGraphAssetEditor::OnGraphSelectionChanged(const FGraphPanelSelectionSet& Selection)
{
	if (WorkingGraphUI) { FocusedGraphEdPtr = WorkingGraphUI; }
	FocusInspectorOnGraphSelection(Selection, true);
}

UObject* FRPGGraphAssetEditor::GetNodeDetailsObject(UEdGraphNode* Node) const
{
	const auto* GraphNode = Cast<URPGGraphNodeBase>(Node);
	return GraphNode ? GraphNode->GetNodeInfoObject() : nullptr;
}

void FRPGGraphAssetEditor::FocusInspectorOnGraphSelection(const TSet<UObject*>& Selection, bool bForceRefresh)
{
	for (UObject* Object : Selection)
	{
		UEdGraphNode* Node = Cast<UEdGraphNode>(Object);
		if (UObject* Payload = GetNodeDetailsObject(Node); Payload && Inspector.IsValid())
		{
			SetUISelectionState(SelectionState_Graph);
			SKismetInspector::FShowDetailsOptions Options(FText::FromString(Node->GetName()), bForceRefresh);
			Options.bShowComponents = false;
			Inspector->ShowDetailsForSingleObject(Payload, Options);
			return;
		}
	}
	FBlueprintEditor::FocusInspectorOnGraphSelection(Selection, bForceRefresh);
}

void FRPGGraphAssetEditor::OnSelectedNodesChangedImpl(const TSet<UObject*>& Selection)
{
	FBlueprintEditor::OnSelectedNodesChangedImpl(Selection);
	FocusInspectorOnGraphSelection(Selection, true);
}

void FRPGGraphAssetEditor::OnGraphNodePropertiesChanged(URPGGraphNodeBase* Node) { Node->SyncPin(); }

void FRPGGraphAssetEditor::OnFinishedChangingProperties(const FPropertyChangedEvent& Event)
{
	FBlueprintEditor::OnFinishedChangingProperties(Event);
	if (UBlueprint* Blueprint = GetBlueprintObj())
	{
		Blueprint->Modify();
		if (Blueprint->GeneratedClass) { Blueprint->GeneratedClass->GetDefaultObject()->Modify(); }
		for (UObject* Object : GetSelectedNodes())
		{
			if (auto* Node = Cast<URPGGraphNodeBase>(Object)) { OnGraphNodePropertiesChanged(Node); }
		}
		FBlueprintEditorUtils::MarkBlueprintAsModified(Blueprint);
		Blueprint->MarkPackageDirty();
	}
}

TSharedRef<SGraphEditor> FRPGGraphAssetEditor::CreateWorkingGraphWidget()
{
	SGraphEditor::FGraphEditorEvents Events;
	Events.OnSelectionChanged.BindSP(this, &FRPGGraphAssetEditor::OnGraphSelectionChanged);
	Events.OnFocused.BindSP(this, &FRPGGraphAssetEditor::OnGraphEditorFocused);
	TSharedRef<SGraphEditor> Widget = SNew(SGraphEditor).IsEditable(true).GraphToEdit(GetWorkingGraph())
		.GraphEvents(Events).AdditionalCommands(GraphCommands);
	SetWorkingGraphUI(Widget);
	return Widget;
}

TSharedRef<SWidget> FRPGGraphAssetEditor::CreateGraphPropertiesWidget()
{
	FDetailsViewArgs Args;
	Args.bAllowSearch = false;
	Args.bHideSelectionTip = true;
	Args.bUpdatesFromSelection = false;
	Args.NotifyHook = this;
	auto& Module = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
	auto Defaults = Module.CreateDetailView(Args);
	Defaults->SetObject(GetClassDefaultsObject());
	Defaults->OnFinishedChangingProperties().AddSP(this, &FRPGGraphAssetEditor::OnFinishedChangingProperties);
	SelectedNodeDetails = Module.CreateDetailView(Args);
	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().FillHeight(1)[ Defaults ]
		+ SVerticalBox::Slot().FillHeight(1)[ SelectedNodeDetails.ToSharedRef() ];
}



void FRPGGraphAssetEditor::RefreshGraphAfterTransaction()
{
	if (!WorkingGraphUI || !WorkingGraph.IsValid()) { return; }
	WorkingGraphUI->ClearSelectionSet();
	for (UEdGraphNode* Node : WorkingGraph->Nodes)
	{
		if (auto* GraphNode = Cast<URPGGraphNodeBase>(Node)) { GraphNode->SyncPin(); }
	}
	WorkingGraphUI->NotifyGraphChanged();
}

void FRPGGraphAssetEditor::PostUndo(bool bSuccess) { RefreshGraphAfterTransaction(); }
void FRPGGraphAssetEditor::PostRedo(bool bSuccess) { RefreshGraphAfterTransaction(); }
void FRPGGraphAssetEditor::Undo() { if (CanUndo()) { GEditor->UndoTransaction(); } }
void FRPGGraphAssetEditor::Redo() { if (CanRedo()) { GEditor->RedoTransaction(); } }
bool FRPGGraphAssetEditor::CanUndo() { return GEditor && GEditor->Trans->CanUndo(); }
bool FRPGGraphAssetEditor::CanRedo() { return GEditor && GEditor->Trans->CanRedo(); }
UObject* FRPGGraphAssetEditor::GetClassDefaultsObject() const
{
	const auto* Blueprint = GetBlueprintObj();
	return Blueprint && Blueprint->GeneratedClass ? Blueprint->GeneratedClass->GetDefaultObject() : nullptr;
}
UEdGraph* FRPGGraphAssetEditor::GetOrCreateSharedEventGraph()
{
	return FRPGGraphEditorUtils::GetOrCreateUbergraphPage(GetBlueprintObj(), GetEventGraphName());
}
void FRPGGraphAssetEditor::OpenEventGraph()
{
	if (UEdGraph* Graph = GetOrCreateSharedEventGraph()) { FKismetEditorUtilities::BringKismetToFocusAttentionOnObject(Graph); }
}
void FRPGGraphAssetEditor::OnWorkingAssetPreSave(const FEdGraphEditAction&) { UpdateWorkingAssetFromGraph(); }

void FRPGGraphAssetEditor::CreateGraphEditorCommands()
{
    GraphCommands = MakeShareable(new FUICommandList);

    GraphCommands->MapAction(
        FGenericCommands::Get().Delete,
        FExecuteAction::CreateSP(this, &FRPGGraphAssetEditor::DeleteSelectedNodes),
        FCanExecuteAction::CreateSP(this, &FRPGGraphAssetEditor::CanDeleteNodes)
    );

    GraphCommands->MapAction(
        FGenericCommands::Get().Cut,
        FExecuteAction::CreateSP(this, &FRPGGraphAssetEditor::CutSelectedNodes),
        FCanExecuteAction::CreateSP(this, &FRPGGraphAssetEditor::CanCutNodes)
    );

    GraphCommands->MapAction(
        FGenericCommands::Get().Copy,
        FExecuteAction::CreateSP(this, &FRPGGraphAssetEditor::CopySelectedNodes),
        FCanExecuteAction::CreateSP(this, &FRPGGraphAssetEditor::CanCopyNodes)
    );

    GraphCommands->MapAction(
        FGenericCommands::Get().Duplicate,
        FExecuteAction::CreateSP(this, &FRPGGraphAssetEditor::DuplicateNodes),
        FCanExecuteAction::CreateSP(this, &FRPGGraphAssetEditor::CanDuplicateNodes)
    );

    GraphCommands->MapAction(
        FGenericCommands::Get().Paste,
        FExecuteAction::CreateSP(this, &FRPGGraphAssetEditor::PasteNodes),
        FCanExecuteAction::CreateSP(this, &FRPGGraphAssetEditor::CanPasteNodes)
    );

    GraphCommands->MapAction(
        FGenericCommands::Get().Undo,
        FExecuteAction::CreateSP(this, &FRPGGraphAssetEditor::Undo),
        FCanExecuteAction::CreateSP(this, &FRPGGraphAssetEditor::CanUndo)
    );

    GraphCommands->MapAction(
        FGenericCommands::Get().Redo,
        FExecuteAction::CreateSP(this, &FRPGGraphAssetEditor::Redo),
        FCanExecuteAction::CreateSP(this, &FRPGGraphAssetEditor::CanRedo)
    );
}

void FRPGGraphAssetEditor::DeleteSelectedNodes()
{
    const auto Focused = FocusedGraphEdPtr.Pin();
    if (Focused && Focused->GetCurrentGraph() != GetWorkingGraph())
    { FBlueprintEditor::DeleteSelectedNodes(); return; }
    if (!WorkingGraphUI.IsValid())
    {
        return;
    }

    const FScopedTransaction Transaction(FGenericCommands::Get().Delete->GetDescription());
    WorkingGraphUI->GetCurrentGraph()->Modify();

    const FGraphPanelSelectionSet SelectedNodes = WorkingGraphUI->GetSelectedNodes();
    WorkingGraphUI->ClearSelectionSet();

    for (FGraphPanelSelectionSet::TConstIterator NodeIt(SelectedNodes); NodeIt; ++NodeIt)
    {
        if (UEdGraphNode* Node = Cast<UEdGraphNode>(*NodeIt))
        {
            if (Node->CanUserDeleteNode())
            {
                Node->Modify();
                Node->DestroyNode();
            }
        }
    }
}

bool FRPGGraphAssetEditor::CanDeleteNodes() const
{
    const auto Focused = FocusedGraphEdPtr.Pin();
    if (Focused && Focused->GetCurrentGraph() != GetWorkingGraph())
    { return FBlueprintEditor::CanDeleteNodes(); }
    // If any of the nodes can be deleted then we should allow deleting
    const FGraphPanelSelectionSet SelectedNodes = GetSelectedNodes();
    for (FGraphPanelSelectionSet::TConstIterator SelectedIter(SelectedNodes); SelectedIter; ++SelectedIter)
    {
        UEdGraphNode* Node = Cast<UEdGraphNode>(*SelectedIter);
        if (Node && Node->CanUserDeleteNode())
        {
            return true;
        }
    }

    return false;
}

void FRPGGraphAssetEditor::CutSelectedNodes()
{
    CopySelectedNodes();
    DeleteSelectedDuplicatableNodes();
}

bool FRPGGraphAssetEditor::CanCutNodes() const
{
    return CanCopyNodes() && CanDeleteNodes();
}

void FRPGGraphAssetEditor::DeleteSelectedDuplicatableNodes()
{
    if (!WorkingGraphUI.IsValid())
    {
        return;
    }

    const FGraphPanelSelectionSet OldSelectedNodes = WorkingGraphUI->GetSelectedNodes();
    WorkingGraphUI->ClearSelectionSet();

    for (FGraphPanelSelectionSet::TConstIterator SelectedIter(OldSelectedNodes); SelectedIter; ++SelectedIter)
    {
        UEdGraphNode* Node = Cast<UEdGraphNode>(*SelectedIter);
        if (Node && Node->CanDuplicateNode())
        {
            WorkingGraphUI->SetNodeSelection(Node, true);
        }
    }

    // Delete the duplicatable nodes
    DeleteSelectedNodes();

    WorkingGraphUI->ClearSelectionSet();

    for (FGraphPanelSelectionSet::TConstIterator SelectedIter(OldSelectedNodes); SelectedIter; ++SelectedIter)
    {
        if (UEdGraphNode* Node = Cast<UEdGraphNode>(*SelectedIter))
        {
            WorkingGraphUI->SetNodeSelection(Node, true);
        }
    }
}

void FRPGGraphAssetEditor::CopySelectedNodes()
{
    const auto Focused = FocusedGraphEdPtr.Pin();
    if (Focused && Focused->GetCurrentGraph() != GetWorkingGraph())
    { FBlueprintEditor::CopySelectedNodes(); return; }
    // Export the selected nodes and place the text on the clipboard
    FGraphPanelSelectionSet SelectedNodes = GetSelectedNodes();

    FString ExportedText;
    TMap<UObject*, UObject*> PayloadOuters;

    int32 CopySubNodeIndex = 0;
    for (FGraphPanelSelectionSet::TIterator SelectedIter(SelectedNodes); SelectedIter; ++SelectedIter)
    {
        UEdGraphNode* Node = Cast<UEdGraphNode>(*SelectedIter);
        if (!Node)
        {
            SelectedIter.RemoveCurrent();
            continue;
        }

        if (auto* RPGNode = Cast<URPGGraphNodeBase>(Node))
        {
            if (UObject* Payload = RPGNode->GetNodeInfoObject()) { PayloadOuters.Add(Payload, Payload->GetOuter()); }
        }
        Node->PrepareForCopying();
    }

    FEdGraphUtilities::ExportNodesToText(SelectedNodes, ExportedText);
    // Clipboard export must not change the source asset's object paths.
    for (const auto& Pair : PayloadOuters)
    { Pair.Key->Rename(nullptr, Pair.Value, REN_DontCreateRedirectors | REN_NonTransactional); }
    FPlatformApplicationMisc::ClipboardCopy(*ExportedText);
}

bool FRPGGraphAssetEditor::CanCopyNodes() const
{
    const auto Focused = FocusedGraphEdPtr.Pin();
    if (Focused && Focused->GetCurrentGraph() != GetWorkingGraph())
    { return FBlueprintEditor::CanCopyNodes(); }
    // If any of the nodes can be duplicated then we should allow copying
    const FGraphPanelSelectionSet SelectedNodes = GetSelectedNodes();
    for (FGraphPanelSelectionSet::TConstIterator SelectedIter(SelectedNodes); SelectedIter; ++SelectedIter)
    {
        UEdGraphNode* Node = Cast<UEdGraphNode>(*SelectedIter);
        if (Node && Node->CanDuplicateNode())
        {
            return true;
        }
    }

    return false;
}

void FRPGGraphAssetEditor::DuplicateNodes()
{
    CopySelectedNodes();
    PasteNodes();
}

bool FRPGGraphAssetEditor::CanDuplicateNodes() const
{
    return CanCopyNodes();
}

void FRPGGraphAssetEditor::PasteNodes()
{
    if (WorkingGraphUI)
    {
        PasteNodesHere(WorkingGraphUI->GetPasteLocation());
    }
}

void FRPGGraphAssetEditor::PasteNodesHere(const FVector2D& Location)
{
    if (!WorkingGraph.IsValid() || !WorkingGraphUI.IsValid() || !CanPasteNodes()) { return; }
    const FScopedTransaction Transaction(NSLOCTEXT("RPGGraphEditor", "PasteNodes", "Paste Graph Nodes"));
    WorkingGraph->Modify();

	// Get the clipboard content
    FString ClipboardContent;
    FPlatformApplicationMisc::ClipboardPaste(ClipboardContent);

    if (FEdGraphUtilities::CanImportNodesFromText(WorkingGraphUI->GetCurrentGraph(), ClipboardContent))
    {
        // Import the nodes from the clipboard content
        TSet<UEdGraphNode*> PastedNodes;
        FEdGraphUtilities::ImportNodesFromText(WorkingGraph.Get(), ClipboardContent, PastedNodes);

        // Set the pasted nodes' positions
        FVector2D AveragePos(0.0f, 0.0f);
        for (UEdGraphNode* Node : PastedNodes)
        {
            AveragePos.X += Node->NodePosX;
            AveragePos.Y += Node->NodePosY;
        }

        // Calculate the average position
        const int32 NumNodes = PastedNodes.Num();
        if (NumNodes > 0)
        {
            AveragePos /= static_cast<float>(NumNodes);
        }

        // Move the nodes to the new location
        WorkingGraphUI->ClearSelectionSet();
        for (UEdGraphNode* Node : PastedNodes)
        {
            Node->Modify();

            Node->NodePosX = Node->NodePosX - AveragePos.X + Location.X;
            Node->NodePosY = Node->NodePosY - AveragePos.Y + Location.Y;
            Node->SnapToGrid(16);

            WorkingGraphUI->SetNodeSelection(Node, true);
            Node->CreateNewGuid();
        }
    }
	else if (CanPasteDomainText(ClipboardContent))
	{
		// Parse the text and create nodes
        PasteDomainText(WorkingGraph.Get(), ClipboardContent, Location);
	}

    WorkingGraphUI->NotifyGraphChanged();
}

bool FRPGGraphAssetEditor::CanPasteNodes() const
{
    const auto Focused = FocusedGraphEdPtr.Pin();
    if (Focused && Focused->GetCurrentGraph() != GetWorkingGraph())
    { return FBlueprintEditor::CanPasteNodes(); }
    if (!WorkingGraphUI.IsValid())
    {
        return false;
    }
    
    FString ClipboardContent;
    FPlatformApplicationMisc::ClipboardPaste(ClipboardContent);

    bool bCanImport = FEdGraphUtilities::CanImportNodesFromText(WorkingGraphUI->GetCurrentGraph(), ClipboardContent);
    bool bCanParse = CanPasteDomainText(ClipboardContent);
    
    return bCanImport || bCanParse;
}


void FRPGGraphAssetEditor::PasteNodesHere(UEdGraph* Graph, const FVector2f& Location)
{
    if (Graph == GetWorkingGraph()) { PasteNodesHere(FVector2D(Location)); }
    else { FBlueprintEditor::PasteNodesHere(Graph, Location); }
}
