// Copyright Ironic Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "HAL/PlatformProcess.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#include "SaveGame/MetaDataSaveGame.h"
#include "SaveGame/RPGSaveGameMetadata.h"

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

#endif
