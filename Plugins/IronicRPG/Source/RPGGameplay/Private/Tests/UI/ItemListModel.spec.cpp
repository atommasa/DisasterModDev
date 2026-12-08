// Copyright Ironic Studio. All Rights Reserved.

#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "UI/ItemListModel.h"

#include "AssetRegistry/AssetData.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Engine/Texture2D.h"
#include "Items/ItemAsset.h"
#include "Misc/AutomationTest.h"
#include "UObject/StrongObjectPtr.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FItemListModelTest, "IronicRPG.RPGGameplay.InventoryUI.StableRows", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FItemListModelTest::RunTest(const FString&)
{
	const FString FixturePath = TEXT("/Temp/ItemListModel/") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	UPackage* Package = CreatePackage(*FixturePath);
	TArray<FPrimaryAssetId> Registered;
	UAssetManager& AssetManager = UAssetManager::Get();
	const FGameplayTag Category = FGameplayTag::RequestGameplayTag(TEXT("Menu.State.PauseMenuOpening"));
	const auto Register = [&](FRPGId Id, bool bStackable, EItemStorageMode Mode)
	{
		UItemAsset* Asset = NewObject<UItemAsset>(Package, Id.Id);
		*FindFProperty<FStructProperty>(UItemAsset::StaticClass(), TEXT("Id"))->ContainerPtrToValuePtr<FRPGId>(Asset) = Id;
		Asset->StorageMode = Mode;
		Asset->bStackable = bStackable;
		Asset->CategoryTags.AddTag(Category);
		Asset->Icon = NewObject<UTexture2D>(Asset);
		const FPrimaryAssetId AssetId = Id.ToPrimaryAssetId();
		AssetManager.RegisterSpecificPrimaryAsset(AssetId, FAssetData(Asset));
		if (const TSharedPtr<FStreamableHandle> Handle = AssetManager.LoadPrimaryAsset(AssetId))
		{
			Handle->WaitUntilComplete();
		}
		Registered.Add(AssetId);
		return Asset;
	};
	const FRPGId StackId(TEXT("i9860"));
	const FRPGId SplitId(TEXT("i9861"));
	const FRPGId InstanceItemId(TEXT("i9862"));
	const FRPGId MissingId(TEXT("i9863"));
	const UItemAsset* Stack = Register(StackId, true, EItemStorageMode::Counted);
	Register(SplitId, false, EItemStorageMode::Counted);
	Register(InstanceItemId, true, EItemStorageMode::Instanced);

	FItemListRecord StackRecord;
	StackRecord.ItemId = StackId;
	StackRecord.Quantity = 5;
	StackRecord.AvailableQuantity = 4;
	FItemListRecord SplitRecord;
	SplitRecord.ItemId = SplitId;
	SplitRecord.Quantity = 3;
	FItemListRecord FirstInstance;
	FirstInstance.ItemId = InstanceItemId;
	FirstInstance.InstanceId = FGuid::NewGuid();
	FItemListRecord SecondInstance = FirstInstance;
	SecondInstance.InstanceId = FGuid::NewGuid();
	FItemListRecord Missing;
	Missing.ItemId = MissingId;
	Missing.Quantity = 2;

	TStrongObjectPtr<UItemListModel> Model(NewObject<UItemListModel>());
	Model->SetRecords({StackRecord, SplitRecord, FirstInstance, SecondInstance, Missing});
	const auto& Entries = Model->GetEntries();
	if (TestEqual(TEXT("One stack, three identical pieces, two individually tracked pieces and one unavailable definition"), Entries.Num(), 7))
	{
		UItemListEntry* StackEntry = Entries[0];
		UItemListEntry* SecondEntry = Entries[5];
		TestEqual(TEXT("Stack quantity"), StackEntry->Quantity, 5);
		TestEqual(TEXT("Available quantity"), StackEntry->AvailableQuantity, 4);
		TestTrue(TEXT("Definition supplies icon and category"), StackEntry->Icon == Stack->Icon && StackEntry->CategoryTags.HasTagExact(Category));
		TestTrue(TEXT("Split pieces have distinct display identities"), Entries[1]->GetKey() != Entries[2]->GetKey());
		TestTrue(TEXT("Split piece retains its count item identity"), Entries[2]->Quantity == 1 && !Entries[2]->InstanceId.IsValid());
		TestTrue(TEXT("Instance retains GUID and never stacks"), Entries[4]->InstanceId == FirstInstance.InstanceId && !Entries[4]->bStackable);
		TestTrue(TEXT("Missing definition retains stock and disables Use"), Entries[6]->Quantity == 2 && !Entries[6]->Icon && !Entries[6]->bCanUse);

		StackRecord.Quantity = 4;
		Model->SetRecords({StackRecord, SplitRecord, SecondInstance});
		if (TestEqual(TEXT("Consumed instance is removed"), Entries.Num(), 5))
		{
			TestTrue(TEXT("Count change updates the same object"), Entries[0] == StackEntry && Entries[0]->Quantity == 4);
			TestTrue(TEXT("The surviving GUID keeps its object"), Entries[4] == SecondEntry && Entries[4]->InstanceId == SecondInstance.InstanceId);
		}
	}
	Model->Reset();
	for (const FPrimaryAssetId& Id : Registered)
	{
		AssetManager.UnloadPrimaryAsset(Id);
	}
	AssetManager.RemovePrimaryAssetsForTypeInMountPoint(UItemAsset::GetAssetTypeStatic(), FixturePath);
	return true;
}

#endif
