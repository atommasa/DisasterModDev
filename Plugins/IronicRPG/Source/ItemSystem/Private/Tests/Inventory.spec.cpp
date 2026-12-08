// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Tests/InventoryTestTypes.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Engine/AssetManager.h"
#include "Engine/AssetManagerTypes.h"
#include "AssetRegistry/AssetData.h"
#include "Misc/AutomationTest.h"
#include "UObject/UnrealType.h"
#include "SaveGame/RPGSaveGame.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/Paths.h"
#include "Misc/PackageName.h"
#include "HAL/FileManager.h"
#include "NativeGameplayTags.h"
#include "UObject/SavePackage.h"
#include "UObject/GarbageCollection.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_InventoryKey, "Test.IronicRPG.ItemInteraction");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_InventoryWestKey, "Test.IronicRPG.ItemInteraction.West");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_InventoryEastKey, "Test.IronicRPG.ItemInteraction.East");

namespace InventoryTests
{
	struct FFixture
	{
		UGameInstance* GI = NewObject<UGameInstance>(GEngine);
		UInventorySubsystem* Inventory = NewObject<UInventorySubsystem>(GI);
		FString PackagePath = TEXT("/Temp/InventoryAutomation/") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		UItemAsset* Item = NewObject<UItemAsset>(CreatePackage(*PackagePath), TEXT("Item"));
		UInventoryTestObserver* Observer = NewObject<UInventoryTestObserver>();
		FRPGId Id = FRPGId(FName(TEXT("i9898")));
		FPrimaryAssetId PrimaryId = Id.ToPrimaryAssetId();
		TSharedPtr<FStreamableHandle> Handle;
		UWorld* World = nullptr;
		FFixture()
		{
			static int32 NextItemNumber = 9800;
			Id = FRPGId(FName(*FString::Printf(TEXT("i%d"), NextItemNumber++)));
			PrimaryId = Id.ToPrimaryAssetId();
			GI->AddToRoot();
			Observer->AddToRoot();
			auto* Prop = FindFProperty<FStructProperty>(UItemAsset::StaticClass(), TEXT("Id"));
			*Prop->ContainerPtrToValuePtr<FRPGId>(Item) = Id;
			UAssetManager::Get().RegisterSpecificPrimaryAsset(PrimaryId, FAssetData(Item));
			Handle = UAssetManager::Get().LoadPrimaryAsset(PrimaryId);
			if (Handle) { Handle->WaitUntilComplete(); }
			Observer->Inventory = Inventory;
			Inventory->OnItemCountChanged.AddDynamic(Observer, &UInventoryTestObserver::CountChanged);
			Inventory->OnItemUsed.AddDynamic(Observer, &UInventoryTestObserver::Used);
			Inventory->OnInventoryRestored.AddDynamic(Observer, &UInventoryTestObserver::Restored);
		}
		FItemUseContext MakeContext()
		{
			World = UWorld::CreateWorld(EWorldType::Game, false);
			GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
			World->SetGameInstance(GI);
			FItemUseContext Context;
			Context.User = World->SpawnActor<AActor>();
			Context.Target = Context.User;
			return Context;
		}
		~FFixture()
		{
			UAssetManager::Get().UnloadPrimaryAsset(PrimaryId);
			UAssetManager::Get().RemovePrimaryAssetsForTypeInMountPoint(UItemAsset::GetAssetTypeStatic(), PackagePath);
			if (World) { World->DestroyWorld(false); GEngine->DestroyWorldContext(World); }
			Observer->RemoveFromRoot();
			GI->RemoveFromRoot();
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInventoryCountsTest, "IronicRPG.Inventory.CountsAndEvents",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FInventoryCountsTest::RunTest(const FString&)
{
	InventoryTests::FFixture F;
	TestTrue(TEXT("Loaded definition is resolved"), UAssetManager::Get().GetPrimaryAssetObject(F.PrimaryId) == F.Item);
	F.Item->bStackable = false;
	TestTrue(TEXT("Nonstackable items still aggregate"), F.Inventory->AddItem(F.Id, 3).IsSuccess());
	TestEqual(TEXT("Count"), F.Inventory->GetItemCount(F.Id), 3);
	TestEqual(TEXT("Reentrant mutation is rejected"), F.Observer->Reentry, EInventoryResult::Failed);
	TestEqual(TEXT("Insufficient removal"), F.Inventory->RemoveItem(F.Id, 4).Code, EInventoryResult::Failed);
	TestEqual(TEXT("Zero quantity"), F.Inventory->AddItem(F.Id, 0).Code, EInventoryResult::Failed);
	TestEqual(TEXT("Wrong type"), F.Inventory->AddItem(FRPGId(FName(TEXT("c0001"))), 1).Code, EInventoryResult::Failed);
	TestEqual(TEXT("Overflow"), F.Inventory->AddItem(F.Id, MAX_int32).Code, EInventoryResult::Failed);
	TestEqual(TEXT("Only one success event"), F.Observer->Changes, 1);
	auto Snapshot = F.Inventory->GetInventorySnapshot();
	Snapshot.Reset();
	TestEqual(TEXT("Snapshot cannot mutate inventory"), F.Inventory->GetItemCount(F.Id), 3);
	TestTrue(TEXT("Remove exactly all"), F.Inventory->RemoveItem(F.Id, 3).IsSuccess());
	TestTrue(TEXT("Zero keys removed"), F.Inventory->GetInventorySnapshot().IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInventoryUseTest, "IronicRPG.Inventory.UseAndFragments",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FInventoryUseTest::RunTest(const FString&)
{
	InventoryTests::FFixture F;
	auto* Use = NewObject<UItemFragment_Use>(F.Item);
	Use->ActionClass = UInventoryTestUseAction::StaticClass();
	F.Item->Fragments.Add(Use);
	const FItemUseContext Context = F.MakeContext();
	TestTrue(TEXT("Acquire"), F.Inventory->AddItem(F.Id, 3).IsSuccess());
	TestEqual(TEXT("Available snapshot contains three copies"), F.Inventory->GetAvailableInventorySnapshot().FindRef(F.Id), 3);
	FString Diagnostic;
	TestTrue(TEXT("Use counted reference succeeds"), F.Inventory->UseItemReference(F.Id, {}, Context, Diagnostic));
	TestEqual(TEXT("Consumes one"), F.Inventory->GetItemCount(F.Id), 2);
	Context.Target->Tags.Add(TEXT("RejectItemUse"));
	TestEqual(TEXT("Rejected effect"), F.Inventory->UseItem(F.Id, Context).Code, EInventoryResult::Failed);
	TestEqual(TEXT("Rejected use preserves count"), F.Inventory->GetItemCount(F.Id), 2);
	Context.Target->Tags.Reset();
	Use->bConsumeOnSuccess = false;
	TestTrue(TEXT("Reusable succeeds"), F.Inventory->UseItem(F.Id, Context).IsSuccess());
	TestEqual(TEXT("Reusable preserves count"), F.Inventory->GetItemCount(F.Id), 2);
	TestEqual(TEXT("Only successful uses notify"), F.Observer->Uses, 2);
	F.Item->Fragments.Add(NewObject<UItemFragment_Use>(F.Item));
	TestEqual(TEXT("Duplicate provider rejected"), F.Inventory->UseItem(F.Id, Context).Code, EInventoryResult::Failed);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInventoryInstanceTest, "IronicRPG.Inventory.Instances.MatchUseAndRestore",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FInventoryInstanceTest::RunTest(const FString&)
{
	InventoryTests::FFixture F;
	F.Item->StorageMode = EItemStorageMode::Instanced;
	TestFalse(TEXT("Instanced forces unstackable even if legacy value is true"), F.Item->IsStackable());
	auto* Use = NewObject<UItemFragment_Use>(F.Item);
	Use->ActionClass = UInventoryTestUseAction::StaticClass();
	F.Item->Fragments.Add(Use);

	FLootData Loot;
	Loot.ItemId = F.Id;
	Loot.InteractionTag = TAG_InventoryWestKey;
	FItemInstanceData West;
	FItemInstanceData Rejected;
	F.Item->StorageMode = EItemStorageMode::Counted;
	TestFalse(TEXT("Counted loot rejects interaction tag"), F.Inventory->GrantLoot(Loot, Rejected).IsSuccess());
	F.Item->StorageMode = EItemStorageMode::Instanced;
	Loot.Amount = 2;
	TestFalse(TEXT("Instanced loot represents exactly one piece"), F.Inventory->GrantLoot(Loot, Rejected).IsSuccess());
	Loot.Amount = 1;
	TestFalse(TEXT("Count grant cannot create instances"), F.Inventory->AddItem(F.Id, 1).IsSuccess());
	auto* Request = UInventoryItemAsyncAction::RequestGrantLoot(F.Inventory, Loot);
	Request->Completed.AddDynamic(F.Observer, &UInventoryTestObserver::Completed);
	Request->Activate();
	TestTrue(TEXT("Grant west key through reward request"), F.Observer->Result.IsSuccess());
	TestTrue(TEXT("Reward completion identifies the granted instance"), F.Inventory->GetItemInstance(F.Observer->Result.InstanceId, West));
	Loot.InteractionTag = TAG_InventoryEastKey;
	FItemInstanceData East;
	TestTrue(TEXT("Generate east key before pickup"), F.Inventory->CreateLootInstance(Loot, East).IsSuccess());
	TestEqual(TEXT("Creation alone does not grant ownership"), F.Inventory->GetItemInstances().Num(), 1);
	TestTrue(TEXT("Pickup preserves identity"), F.Inventory->ReceiveItemInstance(East).InstanceId == East.InstanceId);
	TestFalse(TEXT("Duplicate pickup of held item is rejected"), F.Inventory->ReceiveItemInstance(East).IsSuccess());
	TestTrue(TEXT("Both GUIDs are valid and unique"), West.InstanceId.IsValid() && East.InstanceId.IsValid() && West.InstanceId != East.InstanceId);
	TestEqual(TEXT("Instances do not enter counted stock"), F.Inventory->GetItemCount(F.Id), 0);

	FInstancedStruct Data;
	F.Inventory->SaveDataTo(Data);
	auto* Save = NewObject<URPGSaveGame>();
	Save->SaveModules.Add(F.Inventory->GetSaveModuleType(), Data);
	TArray<uint8> Bytes;
	TestTrue(TEXT("Write real SaveGame bytes"), UGameplayStatics::SaveGameToMemory(Save, Bytes));
	auto* Loaded = Cast<URPGSaveGame>(UGameplayStatics::LoadGameFromMemory(Bytes));
	if (!TestNotNull(TEXT("Read saved instances"), Loaded)) { return false; }
	F.Inventory->LoadDataFrom(FInstancedStruct());
	TestEqual(TEXT("Empty save clears instance inventory"), F.Inventory->GetItemInstances().Num(), 0);
	F.Inventory->LoadDataFrom(Loaded->SaveModules.FindChecked(F.Inventory->GetSaveModuleType()));
	FItemInstanceData Restored;
	TestTrue(TEXT("Restore east by the original GUID"), F.Inventory->GetItemInstance(East.InstanceId, Restored));
	TestTrue(TEXT("Restore exact tag and existing FRPGId"), Restored.InteractionTag == TAG_InventoryEastKey && Restored.ItemId == F.Id);

	FItemUseContext Context = F.MakeContext();
	auto* Door = F.World->SpawnActor<AActor>();
	auto* Requirement = NewObject<UInventoryTestRequirementProvider>(Door);
	Door->AddInstanceComponent(Requirement);
	Requirement->RegisterComponent();
	Context.Target = Door;
	Requirement->Requirement.ItemId = F.Id;
	Requirement->Requirement.InteractionTag = TAG_InventoryKey;
	TestFalse(TEXT("Parent tag cannot unlock"), F.Inventory->UseItemInstance(West.InstanceId, Context).IsSuccess());
	Requirement->Requirement.InteractionTag = TAG_InventoryWestKey;
	Requirement->Requirement.ItemId = FRPGId(FName(TEXT("i9777")));
	TestFalse(TEXT("Same tag with different item ID cannot unlock"), F.Inventory->UseItemInstance(West.InstanceId, Context).IsSuccess());
	Requirement->Requirement.ItemId = F.Id;
	TestFalse(TEXT("Same item ID with different tag cannot unlock"), F.Inventory->UseItemInstance(East.InstanceId, Context).IsSuccess());
	const auto Matching = F.Inventory->FindMatchingItemInstances(Requirement->Requirement);
	if (TestEqual(TEXT("Query returns only the matching key"), Matching.Num(), 1))
	{
		TestEqual(TEXT("Matching key identity"), Matching[0].InstanceId, West.InstanceId);
	}
	Door->Tags.Add(TEXT("RejectItemUse"));
	TestFalse(TEXT("Action failure preserves the matched key"), F.Inventory->UseItemInstance(West.InstanceId, Context).IsSuccess());
	TestTrue(TEXT("Key still held"), F.Inventory->GetItemInstance(West.InstanceId, Restored));
	Door->Tags.Reset();
	FString Diagnostic;
	TestFalse(TEXT("A GUID from a different definition cannot be used"),
		F.Inventory->UseItemReference(FRPGId(FName(TEXT("i9777"))), West.InstanceId, Context, Diagnostic));
	TestTrue(TEXT("Use matching key from its reference"), F.Inventory->UseItemReference(F.Id, West.InstanceId, Context, Diagnostic));
	TestFalse(TEXT("Selected key consumed"), F.Inventory->GetItemInstance(West.InstanceId, Restored));
	TestTrue(TEXT("Other key still held"), F.Inventory->GetItemInstance(East.InstanceId, Restored));
	TestFalse(TEXT("Using a consumed GUID fails"), F.Inventory->UseItemInstance(West.InstanceId, Context).IsSuccess());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInventorySaveTest, "IronicRPG.Inventory.SaveRoundTripAndReplacement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FInventorySaveTest::RunTest(const FString&)
{
	InventoryTests::FFixture F;
	F.Inventory->AddItem(F.Id, 5);
	URPGSaveGame* Save = NewObject<URPGSaveGame>();
	FInstancedStruct Data;
	F.Inventory->SaveDataTo(Data);
	Save->SaveModules.Add(F.Inventory->GetSaveModuleType(), Data);
	TArray<uint8> Bytes;
	TestTrue(TEXT("Save real envelope bytes"), UGameplayStatics::SaveGameToMemory(Save, Bytes));
	auto* Loaded = Cast<URPGSaveGame>(UGameplayStatics::LoadGameFromMemory(Bytes));
	if (!TestNotNull(TEXT("Load envelope"), Loaded)) { return false; }
	F.Inventory->RemoveItem(F.Id, 2);
	int32 Completed = 0;
	F.Inventory->OnLoadComplete().AddLambda([&Completed]() { ++Completed; });
	F.Inventory->LoadDataFrom(Loaded->SaveModules.FindRef(F.Inventory->GetSaveModuleType()));
	TestEqual(TEXT("Load replaces, never adds"), F.Inventory->GetItemCount(F.Id), 5);
	F.Inventory->LoadDataFrom(Data);
	TestEqual(TEXT("Repeat load idempotent"), F.Inventory->GetItemCount(F.Id), 5);
	TestEqual(TEXT("Restore is not acquisition"), F.Observer->Changes, 2);
	TestEqual(TEXT("Restore events"), F.Observer->Restores, 2);
	TestEqual(TEXT("Completion each load"), Completed, 2);
	FInventorySaveData Invalid;
	Invalid.ItemCounts.Add(F.Id, -1);
	FInstancedStruct Bad;
	Bad.InitializeAs<FInventorySaveData>(Invalid);
	F.Inventory->LoadDataFrom(Bad);
	TestFalse(TEXT("Invalid load blocks gameplay"), F.Inventory->IsReady());
	TestEqual(TEXT("Invalid snapshot not committed"), F.Inventory->GetItemCount(F.Id), 5);
	F.Inventory->LoadDataFrom(FInstancedStruct());
	TestTrue(TEXT("Missing module clears old slot"), F.Inventory->GetInventorySnapshot().IsEmpty());
	TestTrue(TEXT("Valid reset recovers"), F.Inventory->IsReady());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInventoryAsyncTest, "IronicRPG.Inventory.AsyncCancellationAndRevision",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FInventoryAsyncTest::RunTest(const FString&)
{
	InventoryTests::FFixture F;
	auto Request = [&](int32 Quantity)
	{
		auto* Action = UInventoryItemAsyncAction::RequestItemOperation(F.Inventory, EInventoryOperation::Add, F.Id, Quantity, FItemUseContext());
		Action->Completed.AddDynamic(F.Observer, &UInventoryTestObserver::Completed);
		return Action;
	};
	auto* Cancelled = Request(2);
	Cancelled->Cancel(); Cancelled->Activate(); Cancelled->Cancel();
	TestEqual(TEXT("Cancellation exactly once"), F.Observer->Completions, 1);
	TestEqual(TEXT("Cancelled result"), F.Observer->Result.Code, EInventoryResult::Cancelled);
	auto* Stale = Request(2);
	F.Inventory->LoadDataFrom(FInstancedStruct());
	Stale->Activate();
	TestEqual(TEXT("Old state rejected"), F.Observer->Result.Code, EInventoryResult::Cancelled);
	auto* Good = Request(2);
	Good->Activate(); Good->Activate(); Good->Cancel();
	TestEqual(TEXT("One acquisition"), F.Inventory->GetItemCount(F.Id), 2);
	TestEqual(TEXT("Exactly three settlements"), F.Observer->Completions, 3);
	return true;
}

namespace InventoryTests
{
	class FWaitForColdItem : public IAutomationLatentCommand
	{
	public:
		FWaitForColdItem(FAutomationTestBase* InTest, TSharedPtr<FFixture> InFixture, FString InFile, FString InRoot, FString InDir)
			: Test(InTest), Fixture(InFixture), File(MoveTemp(InFile)), Root(MoveTemp(InRoot)), Directory(MoveTemp(InDir)) {}
		virtual bool Update() override
		{
			if (!Fixture->Observer->Completions && FPlatformTime::Seconds() - Started < 15.0) { return false; }
			Test->TestEqual(TEXT("Cold request completes once"), Fixture->Observer->Completions, 1);
			Test->TestEqual(TEXT("Cold definition acquisition succeeds"), Fixture->Observer->Result.Code, EInventoryResult::Success);
			Test->TestEqual(TEXT("Cold acquisition count"), Fixture->Inventory->GetItemCount(Fixture->Id), 2);
			const auto* Loaded = UAssetManager::Get().GetPrimaryAssetObject<UItemAsset>(Fixture->PrimaryId);
			Test->TestNotNull(TEXT("Cold definition was loaded"), Loaded);
			if (Loaded)
			{
				Test->TestFalse(TEXT("Stacking metadata survived save/reload"), Loaded->bStackable);
				const auto* Fragment = Loaded->FindFragmentByClass(UItemFragment_WorldVisual::StaticClass());
				Test->TestNotNull(TEXT("Instanced fragment survived save/reload"), Fragment);
				if (Fragment) { Test->TestTrue(TEXT("Fragment belongs to loaded asset"), Fragment->GetOuter() == Loaded); }
			}
			if (Loaded) { ResetLoaders(Loaded->GetOutermost()); }
			Fixture.Reset();
			IFileManager::Get().Delete(*File, false, true);
			FPackageName::UnRegisterMountPoint(Root, Directory);
			return true;
		}
	private:
		FAutomationTestBase* Test;
		TSharedPtr<FFixture> Fixture;
		FString File, Root, Directory;
		double Started = FPlatformTime::Seconds();
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInventoryColdTest, "IronicRPG.Inventory.ColdAssetAndInstancedFragment",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FInventoryColdTest::RunTest(const FString&)
{
	auto F = MakeShared<InventoryTests::FFixture>();
	const FString Root = TEXT("/InventoryCold") + FGuid::NewGuid().ToString(EGuidFormats::Digits) + TEXT("/");
	const FString Directory = FPaths::ConvertRelativePathToFull(
		FPaths::ProjectSavedDir() / TEXT("Automation/InventoryPhaseA/ColdAssets/") / FGuid::NewGuid().ToString(EGuidFormats::Digits)) + TEXT("/");
	IFileManager::Get().MakeDirectory(*Directory, true);
	FPackageName::RegisterMountPoint(Root, Directory);
	UPackage* Package = CreatePackage(*(Root + TEXT("Item")));
	F->Item->Rename(TEXT("Item"), Package, REN_DontCreateRedirectors | REN_NonTransactional);
	F->Item->SetFlags(RF_Public | RF_Standalone);
	F->Item->bStackable = false;
	F->Item->Fragments.Add(NewObject<UItemFragment_WorldVisual>(F->Item));
	const FString File = Directory / TEXT("Item.uasset");
	FSavePackageArgs Args;
	Args.TopLevelFlags = RF_Public | RF_Standalone;
	Args.SaveFlags = SAVE_NoError | SAVE_BulkDataByReference;
	if (!TestTrue(TEXT("Save fixture asset"), UPackage::SavePackage(Package, F->Item, *File, Args)))
	{
		FPackageName::UnRegisterMountPoint(Root, Directory);
		return false;
	}
	UAssetManager::Get().UnloadPrimaryAsset(F->PrimaryId);
	F->Handle.Reset();
	UAssetManager::Get().RegisterSpecificPrimaryAsset(F->PrimaryId, FAssetData(F->Item));
	F->PackagePath = Root + TEXT("Item");
	F->Item->ClearFlags(RF_Public | RF_Standalone);
	TWeakObjectPtr<UItemAsset> OldAsset(F->Item);
	F->Item = nullptr;
	FlushAsyncLoading();
	CollectGarbage(RF_NoFlags);
	TestFalse(TEXT("Definition is genuinely cold"), OldAsset.IsValid());
	auto* Request = UInventoryItemAsyncAction::RequestItemOperation(F->Inventory, EInventoryOperation::Add, F->Id, 2, FItemUseContext());
	Request->Completed.AddDynamic(F->Observer, &UInventoryTestObserver::Completed);
	Request->Activate();
	ADD_LATENT_AUTOMATION_COMMAND(InventoryTests::FWaitForColdItem(this, F, File, Root, Directory));
	return true;
}
#endif
