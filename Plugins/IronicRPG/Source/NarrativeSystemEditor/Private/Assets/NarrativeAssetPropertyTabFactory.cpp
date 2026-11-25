// Copyright Ironic Studio. All Rights Reserved.


#include "Assets/NarrativeAssetPropertyTabFactory.h"
#include "Assets/NarrativeAssetEditorApp.h"
#include "NarrativeAsset.h"
#include "IDetailsView.h"
#include "PropertyEditorModule.h"

NarrativeAssetPropertyTabFactory::NarrativeAssetPropertyTabFactory(TSharedPtr<class NarrativeAssetEditorApp> InApp)
	: FWorkflowTabFactory(FName("Inspector"), InApp)
{
	_App = InApp;
	TabLabel = FText::FromString("Properties");
	ViewMenuDescription = FText::FromString("Displays the properties view for the current asset.");
	ViewMenuTooltip = FText::FromString("Show the properties view.");
}

TSharedRef<SWidget> NarrativeAssetPropertyTabFactory::CreateTabBody(const FWorkflowTabSpawnInfo& Info) const
{
	TSharedPtr<NarrativeAssetEditorApp> App = _App.Pin();
	if (!App.IsValid())
	{
		return SNullWidget::NullWidget;
	}

	return App->CreateGraphPropertiesWidget();
}

FText NarrativeAssetPropertyTabFactory::GetTabToolTipText(const FWorkflowTabSpawnInfo& Info) const
{
	return FText::FromString(TEXT("A properties view for the current asset."));
}
