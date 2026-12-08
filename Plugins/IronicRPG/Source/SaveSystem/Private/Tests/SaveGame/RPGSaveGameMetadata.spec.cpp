// Copyright Ironic Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "HAL/PlatformProcess.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "SaveGame/MetaDataSaveGame.h"
#include "SaveGame/RPGSaveGameMetadata.h"
#include "SaveGameSubsystem.h"
#include "Settings/SaveSystemSettings.h"
#include "UObject/UnrealType.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGSaveTimeImmediateRoundTripTest, "IronicRPG.SaveSystem.Metadata.ImmediateSaveTimeRoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRPGSaveTimeImmediateRoundTripTest::RunTest(const FString& Parameters)
{
	TestEqual(TEXT("An unset timestamp has a deterministic default"), FRPGSaveGameMetadata().SaveTime.GetTicks(), FDateTime::MinValue().GetTicks());
	for (int32 Index = 0; Index < 20; ++Index)
	{
		UMetaDataSaveGame* Source = NewObject<UMetaDataSaveGame>();
		FRPGSaveGameMetadata Meta;
		Meta.SaveSlotName = TEXT("ImmediateTimeFixture");
		Meta.SaveTime = FDateTime::Now();
		Source->MetaData.Add(Meta.SaveSlotName, FInstancedStruct::Make<FRPGSaveGameMetadata>(Meta));
		TArray<uint8> Bytes;
		if (!TestTrue(TEXT("Immediate metadata serializes"), UGameplayStatics::SaveGameToMemory(Source, Bytes)))
		{
			return false;
		}

		// Reload after the clock advances so a missing timestamp cannot match by coincidence.
		FPlatformProcess::Sleep(0.01f);
		UMetaDataSaveGame* Loaded = Cast<UMetaDataSaveGame>(UGameplayStatics::LoadGameFromMemory(Bytes));
		if (!TestNotNull(TEXT("Immediate metadata reloads"), Loaded))
		{
			return false;
		}
		const FInstancedStruct Copy = Loaded->MetaData.FindRef(Meta.SaveSlotName);
		const FRPGSaveGameMetadata* Actual = Copy.GetPtr<FRPGSaveGameMetadata>();
		if (!TestNotNull(TEXT("The metadata type survives"), Actual))
		{
			return false;
		}
		TestEqual(TEXT("An immediate save preserves its timestamp instead of the reload time"), Actual->SaveTime.GetTicks(), Meta.SaveTime.GetTicks());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGSaveTimeHistoricalRoundTripTest, "IronicRPG.SaveSystem.Metadata.HistoricalSaveTimeRoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRPGSaveTimeHistoricalRoundTripTest::RunTest(const FString& Parameters)
{
	UMetaDataSaveGame* Source = NewObject<UMetaDataSaveGame>();
	FRPGSaveGameMetadata Meta;
	Meta.SaveSlotName = TEXT("HistoricalTimeFixture");
	Meta.SaveTime = FDateTime(2020, 1, 2, 3, 4, 5);
	Meta.PlayTime = FTimespan::FromHours(12);
	Source->MetaData.Add(Meta.SaveSlotName, FInstancedStruct::Make<FRPGSaveGameMetadata>(Meta));
	TArray<uint8> Bytes;
	if (!TestTrue(TEXT("Historical metadata serializes"), UGameplayStatics::SaveGameToMemory(Source, Bytes)))
	{
		return false;
	}
	for (int32 Pass = 0; Pass < 2; ++Pass)
	{
		UMetaDataSaveGame* Loaded = Cast<UMetaDataSaveGame>(UGameplayStatics::LoadGameFromMemory(Bytes));
		if (!TestNotNull(TEXT("Historical metadata reloads"), Loaded))
		{
			return false;
		}
		const FInstancedStruct Copy = Loaded->MetaData.FindRef(Meta.SaveSlotName);
		const FRPGSaveGameMetadata* Actual = Copy.GetPtr<FRPGSaveGameMetadata>();
		if (!TestNotNull(TEXT("The metadata type survives repeated loads"), Actual))
		{
			return false;
		}
		TestEqual(TEXT("Repeated loads preserve the recorded timestamp"), Actual->SaveTime.GetTicks(), Meta.SaveTime.GetTicks());
		TestEqual(TEXT("Play time is preserved"), Actual->PlayTime.GetTicks(), Meta.PlayTime.GetTicks());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGLatestExistingSaveSlotTest, "IronicRPG.SaveSystem.Metadata.LatestExistingSlot",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRPGLatestExistingSaveSlotTest::RunTest(const FString&)
{
	auto* Settings = GetMutableDefault<USaveSystemSettings>();
	const TGuardValue<FString> SlotPrefix(Settings->SaveSlotPrefix, TEXT("GameOverTest.") + FGuid::NewGuid().ToString());
	const TGuardValue<int32> MaxSlots(Settings->MaxSaveSlots, 2);
	auto* Save = NewObject<USaveGameSubsystem>(NewObject<UGameInstance>(GEngine));
	auto* Metadata = NewObject<UMetaDataSaveGame>(Save);
	FindFProperty<FObjectProperty>(Save->GetClass(), TEXT("MetaDataSaveGame"))->SetObjectPropertyValue_InContainer(Save, Metadata);

	const FString Autosave = Save->GetValidSlotName(0);
	const FString ManualSave = Save->GetValidSlotName(1);
	const FString MissingSave = Save->GetValidSlotName(2);
	ON_SCOPE_EXIT
	{
		if (UGameplayStatics::DoesSaveGameExist(Autosave, 0)) { UGameplayStatics::DeleteGameInSlot(Autosave, 0); }
		if (UGameplayStatics::DoesSaveGameExist(ManualSave, 0)) { UGameplayStatics::DeleteGameInSlot(ManualSave, 0); }
	};

	auto SetTimestamp = [Metadata](const FString& Slot, FDateTime Time)
	{
		FRPGSaveGameMetadata Entry;
		Entry.SaveSlotName = Slot;
		Entry.SaveTime = Time;
		Metadata->MetaData.Add(Slot, FInstancedStruct::Make<FRPGSaveGameMetadata>(Entry));
	};
	SetTimestamp(MissingSave, FDateTime(2026, 12, 8));
	TestTrue(TEXT("Stale metadata without files yields an empty selection"), Save->FindLatestExistingSaveSlot().IsEmpty());

	auto* SlotData = NewObject<URPGSaveGame>();
	if (!TestTrue(TEXT("Autosave exists on disk"), UGameplayStatics::SaveGameToSlot(SlotData, Autosave, 0))) { return false; }
	TestEqual(TEXT("An old file without a timestamp is eligible"), Save->FindLatestExistingSaveSlot(), Autosave);
	SetTimestamp(Autosave, FDateTime(2026, 12, 7));
	TestTrue(TEXT("Autosave metadata uses the autosave key"), Save->GetAutoSaveSlotMetaData().IsValid());
	if (!TestTrue(TEXT("Manual save exists on disk"), UGameplayStatics::SaveGameToSlot(SlotData, ManualSave, 0))) { return false; }
	SetTimestamp(ManualSave, FDateTime(2026, 12, 6));
	TestEqual(TEXT("An autosave newer than every existing manual slot wins"), Save->FindLatestExistingSaveSlot(), Autosave);
	SetTimestamp(ManualSave, FDateTime(2026, 12, 7));
	TestEqual(TEXT("Ties use deterministic slot ordering"), Save->FindLatestExistingSaveSlot(), Autosave);
	SetTimestamp(Autosave, FDateTime(2026, 12, 5));
	TestEqual(TEXT("A newer manual slot wins"), Save->FindLatestExistingSaveSlot(), ManualSave);
	return true;
}

#endif
