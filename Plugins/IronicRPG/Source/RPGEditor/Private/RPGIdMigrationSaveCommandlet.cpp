// Copyright Ironic Studio. All Rights Reserved.

#include "RPGIdMigrationSaveCommandlet.h"

#include "RPGIdMigrationSave.h"
#include "HAL/PlatformProcess.h"
#include "Misc/Parse.h"

URPGIdMigrationSaveCommandlet::URPGIdMigrationSaveCommandlet()
{
	IsClient = false;
	IsServer = false;
	IsEditor = true;
	LogToConsole = true;
}

int32 URPGIdMigrationSaveCommandlet::Main(const FString& Params)
{
	const TSharedPtr<FRPGIdMigrationSaveStore> Store = FRPGIdMigrationSave::GetStore();
	FText Error;
	if (!Store)
	{
		return 1;
	}
	if (FParse::Param(*Params, TEXT("RestoreOriginal")))
	{
		if (FPlatformProcess::IsApplicationRunning(TEXT("UnrealEditor.exe")))
		{
			UE_LOG(LogTemp, Error, TEXT("Close all Unreal Editor windows before restoring migration files."));
			return 1;
		}
		if (!Store->RestoreOriginalFiles(Error))
		{
			UE_LOG(LogTemp, Error, TEXT("%s"), *Error.ToString());
			return 1;
		}
	}
	UE_LOG(LogTemp, Display, TEXT("%s"), *Store->Describe().ToString());
	return Store->CheckReady(Error) ? 0 : 1;
}
