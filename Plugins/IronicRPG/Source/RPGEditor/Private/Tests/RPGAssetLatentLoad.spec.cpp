// Copyright Ironic Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Assets/RPGAssetLibrary.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Items/ItemAsset.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGAssetLatentLoadTest, "IronicRPG.RPGEditor.RPGAssetLatentLoad",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRPGAssetLatentLoadTest::RunTest(const FString&)
{
	const FRPGId ItemId(TEXT("i0001"));
	const auto* Item = Cast<UItemAsset>(URPGAssetLibrary::LoadAssetByRPGId(ItemId));
	if (!TestNotNull(TEXT("The reported item resolves to an Item Asset"), Item)) { return false; }

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	AActor* CallbackTarget = World->SpawnActor<AActor>();
	FLatentActionInfo CallSite;
	CallSite.UUID = 1;
	CallSite.CallbackTarget = CallbackTarget;
	TArray<URPGPrimaryAsset*> LoadedAssets;
	URPGAssetLibrary::LoadAssetsByRPGIdAsync(World, { ItemId }, {}, UItemAsset::StaticClass(), LoadedAssets, CallSite);
	TestTrue(TEXT("The first call fills the output array"), LoadedAssets.Num() == 1 && LoadedAssets[0] == Item);

	URPGAssetLibrary::LoadAssetsByRPGIdAsync(World, { FRPGId() }, {}, UItemAsset::StaticClass(), LoadedAssets, CallSite);
	TestTrue(TEXT("A second execution at the same pending Blueprint node preserves the first output"),
		LoadedAssets.Num() == 1 && LoadedAssets[0] == Item);

	++CallSite.UUID;
	URPGAssetLibrary::LoadAssetsByRPGIdAsync(World, { FRPGId(), ItemId, FRPGId() }, {}, UItemAsset::StaticClass(), LoadedAssets, CallSite);
	TestTrue(TEXT("A batch ignores unassigned slots and returns the valid item"), LoadedAssets.Num() == 1 && LoadedAssets[0] == Item);

	++CallSite.UUID;
	URPGAssetLibrary::LoadAssetsByRPGIdAsync(World, { FRPGId() }, {}, UItemAsset::StaticClass(), LoadedAssets, CallSite);
	TestTrue(TEXT("A new call site with no valid IDs returns an empty array"), LoadedAssets.IsEmpty());
	return true;
}

#endif
