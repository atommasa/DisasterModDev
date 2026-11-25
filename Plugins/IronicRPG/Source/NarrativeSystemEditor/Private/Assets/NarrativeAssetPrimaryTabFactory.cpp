// Copyright Ironic Studio. All Rights Reserved.


#include "Assets/NarrativeAssetPrimaryTabFactory.h"
#include "Assets/NarrativeAssetEditorApp.h"
#include "GraphEditor.h"

NarrativeAssetPrimaryTabFactory::NarrativeAssetPrimaryTabFactory(TSharedPtr<class NarrativeAssetEditorApp> InApp)
	: FWorkflowTabFactory(FName("NarrativeAssetPrimaryTab"), InApp)
{
	_App = InApp;
	TabLabel = FText::FromString("Primary");
	ViewMenuDescription = FText::FromString("Displays a primary view.");
	ViewMenuTooltip = FText::FromString("Show the primary view.");
}

TSharedRef<SWidget> NarrativeAssetPrimaryTabFactory::CreateTabBody(const FWorkflowTabSpawnInfo& Info) const
{
	TSharedPtr<NarrativeAssetEditorApp> App = _App.Pin();
	if (!App.IsValid())
	{
		return SNullWidget::NullWidget;
	}

	return App->CreateWorkingGraphWidget();
}

FText NarrativeAssetPrimaryTabFactory::GetTabToolTipText(const FWorkflowTabSpawnInfo& Info) const
{
	return FText::FromString(TEXT("A primary view for doing primary things."));
}
