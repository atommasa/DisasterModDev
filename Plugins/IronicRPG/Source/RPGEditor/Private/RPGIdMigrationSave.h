// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "RPGIdReferenceMigrationPlan.h"
#include "UObject/Object.h"
#include "UObject/StrongObjectPtr.h"
#include "RPGIdMigrationSave.generated.h"

struct FRPGIdMigrationSaveFile
{
	FRPGIdReferenceMigrationArtifact Artifact;
	FString Filename;
	FString BeforeHash;
	FString SavedHash;
	FString UndoSavedHash;
};

/** Keeps the save journal in the same transaction as its authored changes. */
UCLASS(Transient)
class URPGIdMigrationSaveState final : public UObject
{
	GENERATED_BODY()
	friend class FRPGIdMigrationSaveStore;

public:
	void Enlist();
	bool Persist(FText& OutError) const;
	bool IsConverged() const;
	bool Cancel(FText& OutError);

protected:
	virtual void PostEditUndo() override;

private:
	UPROPERTY()
	bool bForward = false;

	FString Directory;
	int64 StartedTicks = 0;
	FRPGId OldId;
	FRPGId NewId;
	ERPGIdReferenceMigrationMode Mode = ERPGIdReferenceMigrationMode::ReleasedMigration;
	TArray<FRPGIdMigrationSaveFile> Files;
	bool bComplete = false;
	bool bLive = false;
	bool bCancelled = false;
	bool bRestoring = false;
	FText PersistenceError;
};

/** Persists recoverable file snapshots before Apply and verifies every save receipt before releasing its gate. */
class FRPGIdMigrationSaveStore
{
public:
	explicit FRPGIdMigrationSaveStore(FString InDirectory);
	bool CheckReady(FText& OutError);
	bool Prepare(const FRPGIdReferenceMigrationPlan& Plan, TArray<FRPGIdMigrationSaveFile> Files,
		URPGIdMigrationSaveState*& OutState, FText& OutError);
	bool RecordSaved(const FString& Filename, FText& OutError);
	bool SaveAll(FText& OutError);
	bool RestoreOriginalFiles(FText& OutError);
	FText Describe() const;

private:
	bool Load(FText& OutError);

private:
	FString Directory;
	TArray<TStrongObjectPtr<URPGIdMigrationSaveState>> States;
	FText InitializationError;
};

/** Production gate shared by Claim, migration Apply and Release validation. */
class FRPGIdMigrationSave
{
public:
	static void Register();
	static void Unregister();
	static bool CheckReady(FText& OutError);
	static TSharedPtr<FRPGIdMigrationSaveStore> GetStore();
	static FString GetDirectory();
#if WITH_DEV_AUTOMATION_TESTS
	static TSharedPtr<FRPGIdMigrationSaveStore> SetTestOverride(TSharedPtr<FRPGIdMigrationSaveStore> Store);
#endif
};
