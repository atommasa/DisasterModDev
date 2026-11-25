// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "RPGDataAssetWizard.h"
#include "Widgets/SCompoundWidget.h"

DECLARE_DELEGATE_OneParam(FOnRPGWizardCreated, URPGPrimaryAsset*);

class SRPGDataAssetWizard : public SCompoundWidget
{
public:
	SLATE_BEGIN_ARGS(SRPGDataAssetWizard) {}
		SLATE_ARGUMENT(TArray<FString>, SourcePaths)
		SLATE_EVENT(FOnRPGWizardCreated, OnCreated)
	SLATE_END_ARGS()

	void Construct(const FArguments& Args);

private:
	FRPGWizardRequest MakeRequest() const;
	FText GetDestination() const;
	FReply CreateAsset();

private:
	TArray<FString> SourcePaths;
	FRPGWizardContext Context;
	TArray<TSharedPtr<FRPGWizardAssetType>> Types;
	TSharedPtr<FRPGWizardAssetType> SelectedType;
	FString AssetName;
	FText DisplayName;
	FString EnteredId;
	FText Error;
	FOnRPGWizardCreated OnCreated;
};
