// Copyright Ironic Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Tests/RPGAssetAsyncTestActor.h"

#include "AssetRegistry/AssetData.h"
#include "Assets/LoadRPGAssetAsync.h"
#include "Engine/AssetManager.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/FileManager.h"
#include "HAL/PlatformTime.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Settings/SaveSystemSettings.h"
#include "UObject/GarbageCollection.h"
#include "UObject/SavePackage.h"
#include "UObject/StrongObjectPtr.h"

namespace
{
	struct FColdAssetLoad
	{
		TStrongObjectPtr<UGameInstance> Game;
		ARPGAssetAsyncTestActor* Observer = nullptr;
		FString Root;
		FString Directory;
		FString PackagePath;
		FString Filename;
		FString MetadataSlot;
		FPrimaryAssetId PrimaryId;
		double StartedAt = 0;

		~FColdAssetLoad()
		{
			UAssetManager::Get().UnloadPrimaryAsset(PrimaryId);
			UAssetManager::Get().RemovePrimaryAssetsForTypeInMountPoint(PrimaryId.PrimaryAssetType, PackagePath);
			if (UPackage* Package = FindPackage(nullptr, *PackagePath)) { ResetLoaders(Package); }
			FPackageName::UnRegisterMountPoint(Root, Directory);
			IFileManager::Get().Delete(*Filename);
			IFileManager::Get().DeleteDirectory(*Directory);
			if (Game.IsValid())
			{
				UWorld* World = Game->GetWorld();
				Game->Shutdown();
				if (World) { World->DestroyWorld(false); GEngine->DestroyWorldContext(World); }
				UGameplayStatics::DeleteGameInSlot(MetadataSlot, 0);
			}
		}
	};
}

DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FVerifyColdAssetActions, TSharedPtr<FColdAssetLoad>, State, FAutomationTestBase*, Test);

bool FVerifyColdAssetActions::Update()
{
	if (FPlatformTime::Seconds() - State->StartedAt > 15.0)
	{
		Test->AddError(TEXT("Two concurrent cold loads did not both complete."));
		return true;
	}
	if (State->Observer->Items.Num() < 2) { return false; }
	Test->TestTrue(TEXT("Independent cold proxies both return the loaded item"),
		State->Observer->Items.Num() == 2 && State->Observer->Items[0] &&
		State->Observer->Items[0] == State->Observer->Items[1]);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGAssetAsyncColdTest, "IronicRPG.RPGEditor.TypedRPGAssetAsyncCold",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRPGAssetAsyncColdTest::RunTest(const FString&)
{
	UAssetManager& Manager = UAssetManager::Get();
	const FRPGId Id(TEXT("i9997"));
	const FPrimaryAssetId PrimaryId = Id.ToPrimaryAssetId();
	if (!TestTrue(TEXT("The cold fixture ID is unused"), !Manager.GetPrimaryAssetPath(PrimaryId).IsValid())) { return false; }

	auto State = MakeShared<FColdAssetLoad>();
	State->PrimaryId = PrimaryId;
	const FString Suffix = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	State->Root = TEXT("/RPGAssetAsyncCold") + Suffix + TEXT("/");
	State->Directory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation") / TEXT("RPGAssetAsyncCold") / Suffix) + TEXT("/");
	State->PackagePath = State->Root + TEXT("Item");
	State->Filename = State->Directory / TEXT("Item.uasset");
	IFileManager::Get().MakeDirectory(*State->Directory, true);
	FPackageName::RegisterMountPoint(State->Root, State->Directory);
	UPackage* Package = CreatePackage(*State->PackagePath);
	auto* Item = NewObject<UItemAsset>(Package, TEXT("Item"), RF_Public | RF_Standalone);
	*FindFProperty<FStructProperty>(UItemAsset::StaticClass(), TEXT("Id"))->ContainerPtrToValuePtr<FRPGId>(Item) = Id;
	FSavePackageArgs Args;
	Args.TopLevelFlags = RF_Public | RF_Standalone;
	if (!TestTrue(TEXT("The temporary item package saves"), UPackage::SavePackage(Package, Item, *State->Filename, Args))) { return false; }
	Manager.RegisterSpecificPrimaryAsset(PrimaryId, FAssetData(Item));
	Item->ClearFlags(RF_Public | RF_Standalone);
	CollectGarbage(RF_NoFlags);
	if (!TestNull(TEXT("The fixture is genuinely cold"), Manager.GetPrimaryAssetObject(PrimaryId))) { return false; }

	auto* Settings = GetMutableDefault<USaveSystemSettings>();
	TGuardValue<FString> Prefix(Settings->SaveSlotPrefix, TEXT("RPGAssetAsyncCold.") + Suffix + TEXT("."));
	State->MetadataSlot = Settings->SaveSlotPrefix + Settings->MetaDataSaveSlotName;
	State->Game.Reset(NewObject<UGameInstance>(GEngine));
	State->Game->InitializeStandalone();
	UWorld* World = State->Game->GetWorld();
	World->InitializeActorsForPlay(FURL());
	State->Observer = World->SpawnActor<ARPGAssetAsyncTestActor>();
	for (int32 Request = 0; Request < 2; ++Request)
	{
		auto* Action = ULoadRPGAssetAsync::LoadRPGAssetByIdAsync(State->Observer, Id, UItemAsset::StaticClass(), {});
		Action->OnSuccess.AddDynamic(State->Observer, &ARPGAssetAsyncTestActor::RecordNativeItem);
		Action->OnFailure.AddDynamic(State->Observer, &ARPGAssetAsyncTestActor::RecordNativeItem);
		Action->Activate();
	}
	TestEqual(TEXT("Cold callbacks have not run before streaming completes"), State->Observer->Items.Num(), 0);
	State->StartedAt = FPlatformTime::Seconds();
	ADD_LATENT_AUTOMATION_COMMAND(FVerifyColdAssetActions(State, this));
	return true;
}
#endif
