// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Inventory/InventoryItemAsyncAction.h"
#include "Misc/AutomationTest.h"
#include "UObject/CoreRedirects.h"
#include "UObject/SoftObjectPath.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"
#include "Kismet/GameplayStatics.h"
#include "SaveGame/RPGSaveGame.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"

namespace InventoryMigrationTests
{
	// Produce a valid old payload; reflected property sizes are calculated by serialization.
	struct FLegacyWriter : FObjectAndNameAsStringProxyArchive
	{
		explicit FLegacyWriter(FArchive& Inner) : FObjectAndNameAsStringProxyArchive(Inner, false) {}
		bool bWroteLegacyPath = false;
		using FObjectAndNameAsStringProxyArchive::operator<<;
		virtual FArchive& operator<<(UObject*& Object) override
		{
			if (Object == FInventorySaveData::StaticStruct())
			{
				bWroteLegacyPath = true;
				FString LegacyPath(TEXT("/Script/RPGGameplay.InventorySaveData"));
				*this << LegacyPath;
				return *this;
			}
			return FObjectAndNameAsStringProxyArchive::operator<<(Object);
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInventoryModuleMigrationTest, "IronicRPG.Inventory.ModuleMigration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FInventoryModuleMigrationTest::RunTest(const FString&)
{
	FSoftClassPath LegacySubsystem(TEXT("/Script/RPGGameplay.InventorySubsystem"));
	LegacySubsystem.FixupCoreRedirects();
	TestTrue(TEXT("Legacy subsystem resolves"), LegacySubsystem.TryLoadClass<UObject>() == UInventorySubsystem::StaticClass());
	FSoftClassPath LegacyAction(TEXT("/Script/RPGGameplay.InventoryItemAsyncAction"));
	LegacyAction.FixupCoreRedirects();
	TestTrue(TEXT("Legacy async node resolves"), LegacyAction.TryLoadClass<UObject>() == UInventoryItemAsyncAction::StaticClass());

	const auto* Values = FCoreRedirects::GetValueRedirects(ECoreRedirectFlags::Type_Enum,
		FCoreRedirectObjectName(TEXT("/Script/RPGGameplay.EInventoryResult")));
	if (!TestNotNull(TEXT("Legacy result value redirects exist"), Values)) { return false; }

	for (const TCHAR* Value : { TEXT("InvalidId"), TEXT("InvalidQuantity"), TEXT("DefinitionNotLoaded"), TEXT("InvalidDefinition"),
		TEXT("InsufficientQuantity"), TEXT("Overflow"), TEXT("NotUsable"), TEXT("InvalidContext"), TEXT("UseRejected"), TEXT("Busy") })
	{
		const FString* Replacement = Values->Find(FString(TEXT("EInventoryResult::")) + Value);
		TestTrue(FString(TEXT("Failure redirects: ")) + Value, Replacement && *Replacement == TEXT("EInventoryResult::Failed"));
	}

	FInventorySaveData Data;
	const FRPGId Id(FName(TEXT("i9898")));
	Data.ItemCounts.Add(Id, 7);
	URPGSaveGame* Save = NewObject<URPGSaveGame>();
	FInstancedStruct Module;
	Module.InitializeAs<FInventorySaveData>(Data);
	Save->SaveModules.Add(FInventorySaveData::StaticStruct()->GetFName(), Module);
	TArray<uint8> Bytes;
	TestTrue(TEXT("Serialize envelope"), UGameplayStatics::SaveGameToMemory(Save, Bytes));
	URPGSaveGame* Loaded = Cast<URPGSaveGame>(UGameplayStatics::LoadGameFromMemory(Bytes));
	if (!TestNotNull(TEXT("New module envelope deserializes"), Loaded)) { return false; }
	TestTrue(TEXT("SaveModules key is unchanged"), Loaded->SaveModules.Contains(TEXT("InventorySaveData")));

	const int64 HeaderSize = UGameplayStatics::StripSaveGameHeader(Bytes).Tell();
	Bytes.SetNum(HeaderSize);
	FMemoryWriter LegacyWriter(Bytes, true);
	LegacyWriter.Seek(HeaderSize);
	InventoryMigrationTests::FLegacyWriter LegacyArchive(LegacyWriter);
	Save->Serialize(LegacyArchive);
	TestTrue(TEXT("Fixture really uses legacy struct path"), LegacyArchive.bWroteLegacyPath);

	URPGSaveGame* LegacySave = Cast<URPGSaveGame>(UGameplayStatics::LoadGameFromMemory(Bytes));
	if (!TestNotNull(TEXT("Legacy envelope deserializes"), LegacySave)) { return false; }
	const FInstancedStruct* Restored = LegacySave->SaveModules.Find(TEXT("InventorySaveData"));
	if (!TestNotNull(TEXT("Legacy module retained"), Restored)) { return false; }
	const FInventorySaveData* RestoredData = Restored->GetPtr<FInventorySaveData>();
	if (!TestNotNull(TEXT("Legacy struct redirects to ItemSystem"), RestoredData)) { return false; }
	TestEqual(TEXT("Legacy count preserved"), RestoredData->ItemCounts.FindRef(Id), 7);

	UGameInstance* GI = NewObject<UGameInstance>(GEngine);
	UInventorySubsystem* Inventory = NewObject<UInventorySubsystem>(GI);
	Inventory->LoadDataFrom(*Restored);
	TestEqual(TEXT("New subsystem accepts migrated data"), Inventory->GetItemCount(Id), 7);
	const FInventoryResult Failure = Inventory->RemoveItem(Id, 8);
	TestEqual(TEXT("Failures share one status"), Failure.Code, EInventoryResult::Failed);
	TestFalse(TEXT("Failure still explains its cause"), Failure.Diagnostic.IsEmpty());
	TestEqual(TEXT("Failure cannot partially remove"), Inventory->GetItemCount(Id), 7);
	return true;
}
#endif
