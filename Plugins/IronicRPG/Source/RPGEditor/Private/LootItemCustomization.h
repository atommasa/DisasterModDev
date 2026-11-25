// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "IPropertyTypeCustomization.h"
#include "IDetailChildrenBuilder.h"
#include "DetailWidgetRow.h"
#include "IDetailPropertyRow.h"
#include "PropertyHandle.h"
#include "Engine/AssetManager.h"
#include "AssetRegistry/AssetData.h"
#include "Items/ItemAsset.h"
#include "Items/LootTable.h"

class FLootItemCustomization : public IPropertyTypeCustomization
{
public:
	static TSharedRef<IPropertyTypeCustomization> MakeInstance() { return MakeShared<FLootItemCustomization>(); }

	virtual void CustomizeHeader(TSharedRef<IPropertyHandle> Property, FDetailWidgetRow& Row, IPropertyTypeCustomizationUtils&) override
	{
		Row.NameContent()[Property->CreatePropertyNameWidget()];
	}

	virtual void CustomizeChildren(TSharedRef<IPropertyHandle> Property, IDetailChildrenBuilder& Builder,
		IPropertyTypeCustomizationUtils&) override
	{
		Builder.AddProperty(Property->GetChildHandle(GET_MEMBER_NAME_CHECKED(FLootData, ItemId)).ToSharedRef());
		Builder.AddProperty(Property->GetChildHandle(GET_MEMBER_NAME_CHECKED(FLootData, LootRate)).ToSharedRef());
		Builder.AddProperty(Property->GetChildHandle(GET_MEMBER_NAME_CHECKED(FLootData, Amount)).ToSharedRef())
			.Visibility(TAttribute<EVisibility>::CreateLambda([Property]() { return GetVisibility(Property, false); }));
		Builder.AddProperty(Property->GetChildHandle(GET_MEMBER_NAME_CHECKED(FLootData, InteractionTag)).ToSharedRef())
			.Visibility(TAttribute<EVisibility>::CreateLambda([Property]() { return GetVisibility(Property, true); }));
	}

private:
	static EVisibility GetVisibility(const TSharedRef<IPropertyHandle>& Property, bool bForTag)
	{
		TArray<void*> Values;
		Property->AccessRawData(Values);
		for (const void* Value : Values)
		{
			const auto* Loot = static_cast<const FLootData*>(Value);
			if (!Loot) { continue; }
			if (bForTag ? Loot->InteractionTag.IsValid() : Loot->Amount != 1) { return EVisibility::Visible; }
			if (!Loot->ItemId.IsValid()) { continue; }
			auto& Manager = UAssetManager::Get();
			const FPrimaryAssetId AssetId = Loot->ItemId.ToPrimaryAssetId();
			const auto* Item = Cast<UItemAsset>(Manager.GetPrimaryAssetObject(AssetId));
			FAssetData Data;
			const bool bHasAssetData = !Item && Manager.GetPrimaryAssetData(AssetId, Data);
			const FString Mode = bHasAssetData ? Data.GetTagValueRef<FString>(GET_MEMBER_NAME_CHECKED(UItemAsset, StorageMode)) : FString();
			const bool bInstanced = Item ? Item->IsInstanced() : (Mode == TEXT("Instanced") || Mode == TEXT("EItemStorageMode::Instanced"));
			if (bForTag == bInstanced) { return EVisibility::Visible; }
		}
		return EVisibility::Collapsed;
	}
};
