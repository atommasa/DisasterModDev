// Copyright Ironic Studio. All Rights Reserved.

#include "RPGIdReferenceViewer.h"

#include "AssetRegistry/AssetIdentifier.h"
#include "DataTypes/RPGId.h"
#include "Editor.h"

bool RPGIdReferenceViewer::CanOpen(FName Id)
{
	return FRPGId(Id).IsValid() && FEditorDelegates::OnOpenReferenceViewer.IsBound();
}

void RPGIdReferenceViewer::Open(FName Id)
{
	if (CanOpen(Id))
	{
		FEditorDelegates::OnOpenReferenceViewer.Broadcast({ FAssetIdentifier(FRPGId::StaticStruct(), Id) }, FReferenceViewerParams());
	}
}
