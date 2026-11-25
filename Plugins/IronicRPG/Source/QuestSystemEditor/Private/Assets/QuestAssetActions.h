// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "AssetTypeActions/AssetTypeActions_Blueprint.h"

class FQuestAssetActions : public FAssetTypeActions_Blueprint
{
public:
	explicit FQuestAssetActions(EAssetTypeCategories::Type Category) : AssetCategory(Category) {}
	virtual FText GetName() const override { return NSLOCTEXT("QuestEditor", "AssetName", "Quest Asset"); }
	virtual FColor GetTypeColor() const override { return FColor(47, 128, 96); }
	virtual UClass* GetSupportedClass() const override;
	virtual uint32 GetCategories() override { return AssetCategory; }
	virtual void OpenAssetEditor(const TArray<UObject*>& Objects, TSharedPtr<IToolkitHost> Host = nullptr) override;

private:
	EAssetTypeCategories::Type AssetCategory;
};
