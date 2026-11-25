// Copyright Ironic Studio. All Rights Reserved.

#include "RPGIdMigrationSave.h"

#include "RPGIdReferenceMigrationHandoff.h"
#include "Editor.h"
#include "FileHelpers.h"
#include "HAL/FileManager.h"
#include "Misc/ConfigCacheIni.h"
#include "Misc/FileHelper.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/SecureHash.h"
#include "Serialization/BufferArchive.h"
#include "Serialization/MemoryReader.h"
#include "UObject/ObjectSaveContext.h"
#include "UObject/Package.h"

namespace
{
	constexpr uint32 JournalMagic = 0x524D534A;
	constexpr uint32 JournalSchema = 1;
	constexpr int32 MaximumFiles = 4096;
	TSharedPtr<FRPGIdMigrationSaveStore> ProductionStore;
#if WITH_DEV_AUTOMATION_TESTS
	TSharedPtr<FRPGIdMigrationSaveStore> TestOverride;
#endif
	FDelegateHandle SavedHandle;

	FString FullPath(const FString& Path)
	{
		FString Result = FPaths::ConvertRelativePathToFull(Path);
		FPaths::NormalizeFilename(Result);
		FPaths::CollapseRelativeDirectories(Result);
		return Result;
	}

	bool Fail(FText& Error, const FString& Message)
	{
		Error = FText::FromString(Message);
		return false;
	}

	FString HashFile(const FString& Filename)
	{
		return IFileManager::Get().FileExists(*Filename) ? LexToString(FMD5Hash::HashFile(*Filename)) : FString();
	}

	bool AllowedFile(const FString& Filename)
	{
		const FString Path = FullPath(Filename);
		const bool bContent = FPaths::IsUnderDirectory(Path, FullPath(FPaths::ProjectContentDir()))
			|| FPaths::IsUnderDirectory(Path, FullPath(FPaths::ProjectPluginsDir() / TEXT("IronicRPG/Content")));
		const bool bFixture = FPaths::IsUnderDirectory(Path, FullPath(FPaths::ProjectSavedDir() / TEXT("Automation/RPGIdMigrationSave")));
		return (bContent && (Path.EndsWith(TEXT(".uasset")) || Path.EndsWith(TEXT(".umap")))) || bFixture
			|| Path == FullPath(FPaths::ProjectConfigDir() / TEXT("DefaultIronicRPG.ini"));
	}

	FString BackupPath(const FString& Directory, const int32 Index)
	{
		return Directory / FString::Printf(TEXT("%d.before"), Index);
	}

	bool AtomicWrite(const FString& Filename, const TArray<uint8>& Bytes, FText& Error)
	{
		const FString Temporary = Filename + TEXT(".tmp");
		if (!FFileHelper::SaveArrayToFile(Bytes, *Temporary)
			|| !IFileManager::Get().Move(*Filename, *Temporary, true, false, false, true))
		{
			return Fail(Error, TEXT("Could not atomically persist the migration save journal: ") + Filename);
		}
		return true;
	}

	void PackageSaved(const FString& Filename, UPackage*, FObjectPostSaveContext Context)
	{
		const TSharedPtr<FRPGIdMigrationSaveStore> Store = FRPGIdMigrationSave::GetStore();
		if (Store && Context.SaveSucceeded() && !Context.IsFromAutoSave() && !Context.IsCooking()
			&& !Context.IsProceduralSave())
		{
			FText Error;
			if (!Store->RecordSaved(Filename, Error))
			{
				UE_LOG(LogTemp, Error, TEXT("%s"), *Error.ToString());
			}
		}
	}
}

bool URPGIdMigrationSaveState::Persist(FText& OutError) const
{
	FBufferArchive Archive;
	uint32 Magic = JournalMagic;
	uint32 Schema = JournalSchema;
	uint8 ModeByte = static_cast<uint8>(Mode);
	bool Forward = bForward;
	bool Complete = bComplete;
	bool Restoring = bRestoring;
	FString Old = OldId.ToString();
	FString New = NewId.ToString();
	int32 Count = Files.Num();
	int64 Started = StartedTicks;
	Archive << Magic << Schema << Started << ModeByte << Forward << Complete << Restoring << Old << New << Count;
	for (const FRPGIdMigrationSaveFile& File : Files)
	{
		uint8 Kind = static_cast<uint8>(File.Artifact.Kind);
		FString Identifier = File.Artifact.Identifier;
		FString Filename = File.Filename;
		FString Before = File.BeforeHash;
		FString Saved = File.SavedHash;
		FString Undone = File.UndoSavedHash;
		Archive << Kind << Identifier << Filename << Before << Saved << Undone;
	}
	return AtomicWrite(Directory / TEXT("journal.bin"), Archive, OutError);
}

void URPGIdMigrationSaveState::Enlist()
{
	bForward = false;
	Modify();
	bForward = true;
}

bool URPGIdMigrationSaveState::IsConverged() const
{
	for (const FRPGIdMigrationSaveFile& File : Files)
	{
		const FString Expected = bForward ? File.SavedHash : File.UndoSavedHash.IsEmpty() ? File.BeforeHash : File.UndoSavedHash;
		if (Expected.IsEmpty() || HashFile(File.Filename) != Expected)
		{
			return false;
		}
		if (File.Artifact.Kind == ERPGIdReferenceMigrationArtifactKind::Package)
		{
			const UPackage* Package = FindPackage(nullptr, *File.Artifact.Identifier);
			if (Package && Package->IsDirty())
			{
				return false;
			}
		}
	}
	return true;
}

bool URPGIdMigrationSaveState::Cancel(FText& OutError)
{
	bForward = false;
	bComplete = true;
	bCancelled = true;
	bRestoring = false;
	if (!Persist(OutError))
	{
		bComplete = false;
		bCancelled = false;
		PersistenceError = OutError;
		return false;
	}
	return true;
}

void URPGIdMigrationSaveState::PostEditUndo()
{
	Super::PostEditUndo();
	if (!bCancelled)
	{
		bComplete = false;
		bLive = true;
		PersistenceError = FText::GetEmpty();
		if (!Persist(PersistenceError))
		{
			UE_LOG(LogTemp, Error, TEXT("%s"), *PersistenceError.ToString());
		}
	}
}

FRPGIdMigrationSaveStore::FRPGIdMigrationSaveStore(FString InDirectory) : Directory(FullPath(InDirectory))
{
	Load(InitializationError);
}

bool FRPGIdMigrationSaveStore::Load(FText& OutError)
{
	TArray<FString> Directories;
	IFileManager::Get().FindFiles(Directories, *(Directory / TEXT("*")), false, true);
	for (const FString& Name : Directories)
	{
		FGuid Guid;
		if (!FGuid::ParseExact(Name, EGuidFormats::Digits, Guid))
		{
			continue;
		}
		const FString OperationDirectory = Directory / Name;
		TArray<uint8> Bytes;
		const FString Filename = OperationDirectory / TEXT("journal.bin");
		if (!IFileManager::Get().FileExists(*Filename))
		{
			continue;
		}
		if (IFileManager::Get().FileSize(*Filename) > 4 * 1024 * 1024 || !FFileHelper::LoadFileToArray(Bytes, *Filename))
		{
			return Fail(OutError, TEXT("Migration save journal cannot be read: ") + Filename);
		}
		TStrongObjectPtr<URPGIdMigrationSaveState> State(NewObject<URPGIdMigrationSaveState>(
			GetTransientPackage(), NAME_None, RF_Transactional));
		State->Directory = OperationDirectory;
		FMemoryReader Archive(Bytes);
		Archive.ArMaxSerializeSize = 4 * 1024 * 1024;
		uint32 Magic = 0;
		uint32 Schema = 0;
		uint8 Mode = 0;
		FString Old;
		FString New;
		int32 Count = 0;
		Archive << Magic << Schema;
		if (Archive.IsError() || Magic != JournalMagic || Schema != JournalSchema)
		{
			return Fail(OutError, TEXT("Migration save journal has an invalid header: ") + Filename);
		}
		Archive << State->StartedTicks << Mode << State->bForward << State->bComplete << State->bRestoring << Old << New << Count;
		if (Archive.IsError() || Magic != JournalMagic || Schema != JournalSchema || Mode > 1 || Count < 1 || Count > MaximumFiles)
		{
			return Fail(OutError, TEXT("Migration save journal has an invalid header: ") + Filename);
		}
		State->OldId = FRPGId(*Old);
		State->NewId = FRPGId(*New);
		State->Mode = static_cast<ERPGIdReferenceMigrationMode>(Mode);
		TSet<FString> Seen;
		for (int32 Index = 0; Index < Count; ++Index)
		{
			FRPGIdMigrationSaveFile File;
			uint8 Kind = 0;
			Archive << Kind << File.Artifact.Identifier << File.Filename << File.BeforeHash << File.SavedHash << File.UndoSavedHash;
			if (Archive.IsError() || Kind > 1 || !AllowedFile(File.Filename) || Seen.Contains(FullPath(File.Filename))
				|| File.BeforeHash.Len() != 32 || (!File.SavedHash.IsEmpty() && File.SavedHash.Len() != 32)
				|| (!File.UndoSavedHash.IsEmpty() && File.UndoSavedHash.Len() != 32))
			{
				return Fail(OutError, TEXT("Migration save journal contains an invalid artifact: ") + Filename);
			}
			File.Artifact.Kind = static_cast<ERPGIdReferenceMigrationArtifactKind>(Kind);
			Seen.Add(FullPath(File.Filename));
			State->Files.Add(MoveTemp(File));
		}
		if (!Archive.AtEnd() || !State->OldId.IsValid() || !State->NewId.IsValid())
		{
			return Fail(OutError, TEXT("Migration save journal contains invalid identity or trailing data: ") + Filename);
		}
		States.Add(MoveTemp(State));
	}
	States.Sort([](const TStrongObjectPtr<URPGIdMigrationSaveState>& A, const TStrongObjectPtr<URPGIdMigrationSaveState>& B)
	{
		return A->StartedTicks < B->StartedTicks;
	});
	return true;
}

bool FRPGIdMigrationSaveStore::CheckReady(FText& OutError)
{
	if (!InitializationError.IsEmpty())
	{
		OutError = InitializationError;
		return false;
	}
	for (const TStrongObjectPtr<URPGIdMigrationSaveState>& State : States)
	{
		if (!State->PersistenceError.IsEmpty())
		{
			OutError = State->PersistenceError;
			return false;
		}
		if (State->bComplete || State->bCancelled)
		{
			continue;
		}
		if (State->bRestoring || !State->IsConverged())
		{
			return Fail(OutError, TEXT("RPG Id migration has unsaved or mismatched artifacts. Open Tools > RPGId Manager. ")
				+ State->Directory);
		}
		State->bComplete = true;
		if (!State->Persist(OutError))
		{
			State->bComplete = false;
			return false;
		}
	}
	return true;
}

bool FRPGIdMigrationSaveStore::Prepare(const FRPGIdReferenceMigrationPlan& Plan, TArray<FRPGIdMigrationSaveFile> Files,
	URPGIdMigrationSaveState*& OutState, FText& OutError)
{
	OutState = nullptr;
	if (!CheckReady(OutError))
	{
		return false;
	}
	if (Files.IsEmpty() || Files.Num() > MaximumFiles || Files.Num() != Plan.RequiredArtifacts.Num())
	{
		return Fail(OutError, TEXT("Migration save preflight requires every exact artifact."));
	}
	TSet<FString> Seen;
	for (FRPGIdMigrationSaveFile& File : Files)
	{
		File.Filename = FullPath(File.Filename);
		if (!Plan.RequiredArtifacts.Contains(File.Artifact) || Seen.Contains(File.Filename) || !AllowedFile(File.Filename)
			|| IFileManager::Get().IsReadOnly(*File.Filename) || HashFile(File.Filename).IsEmpty())
		{
			return Fail(OutError, TEXT("Migration save preflight could not snapshot a writable artifact: ") + File.Filename);
		}
		Seen.Add(File.Filename);
		File.BeforeHash = HashFile(File.Filename);
		File.SavedHash.Reset();
		File.UndoSavedHash.Reset();
	}
	TStrongObjectPtr<URPGIdMigrationSaveState> State(NewObject<URPGIdMigrationSaveState>(
		GetTransientPackage(), NAME_None, RF_Transactional));
	State->Directory = Directory / FGuid::NewGuid().ToString(EGuidFormats::Digits);
	State->StartedTicks = FDateTime::UtcNow().GetTicks();
	State->OldId = Plan.OldId;
	State->NewId = Plan.NewId;
	State->Mode = Plan.Mode;
	State->Files = MoveTemp(Files);
	State->bForward = true;
	State->bLive = true;
	if (!IFileManager::Get().MakeDirectory(*State->Directory, true))
	{
		return Fail(OutError, TEXT("Could not create the migration backup directory."));
	}
	for (int32 Index = 0; Index < State->Files.Num(); ++Index)
	{
		const FRPGIdMigrationSaveFile& File = State->Files[Index];
		const FString Backup = BackupPath(State->Directory, Index);
		if (IFileManager::Get().Copy(*Backup, *File.Filename, false) != COPY_OK || HashFile(Backup) != File.BeforeHash)
		{
			return Fail(OutError, TEXT("Could not verify a migration backup: ") + File.Filename);
		}
	}
	if (!State->Persist(OutError))
	{
		return false;
	}
	OutState = State.Get();
	States.Add(MoveTemp(State));
	return true;
}

bool FRPGIdMigrationSaveStore::RecordSaved(const FString& Filename, FText& OutError)
{
	if (!InitializationError.IsEmpty())
	{
		OutError = InitializationError;
		return false;
	}
	for (const TStrongObjectPtr<URPGIdMigrationSaveState>& State : States)
	{
		if (!State->bLive || State->bComplete || State->bCancelled)
		{
			continue;
		}
		for (FRPGIdMigrationSaveFile& File : State->Files)
		{
			if (FullPath(Filename) == File.Filename)
			{
				FString& Receipt = State->bForward ? File.SavedHash : File.UndoSavedHash;
				Receipt = HashFile(File.Filename);
				if (Receipt.IsEmpty() || !State->Persist(OutError))
				{
					return false;
				}
			}
		}
	}
	return true;
}

bool FRPGIdMigrationSaveStore::SaveAll(FText& OutError)
{
	if (!InitializationError.IsEmpty() || !GEditor || GEditor->PlayWorld || IsRunningCookCommandlet())
	{
		return Fail(OutError, TEXT("Migration Save All is unavailable: ") + InitializationError.ToString());
	}
	if (GIsRunningUnattendedScript)
	{
		return Fail(OutError, TEXT("Use RPGId Manager outside a running editor script."));
	}
	for (const TStrongObjectPtr<URPGIdMigrationSaveState>& State : ReverseIterate(States))
	{
		if (State->bComplete || State->bCancelled)
		{
			continue;
		}
		if (!State->bLive)
		{
			return Fail(OutError, TEXT("This partial migration was restored from disk. Close the Editor and run the recovery commandlet."));
		}
		TArray<UPackage*> Packages;
		for (const FRPGIdMigrationSaveFile& File : State->Files)
		{
			if (IFileManager::Get().IsReadOnly(*File.Filename))
			{
				return Fail(OutError, TEXT("Make every migration artifact writable before Save All: ") + File.Filename);
			}
			if (File.Artifact.Kind == ERPGIdReferenceMigrationArtifactKind::Package)
			{
				UPackage* Package = FindPackage(nullptr, *File.Artifact.Identifier);
				if (!Package)
				{
					return Fail(OutError, TEXT("A migration package is no longer loaded; recovery is required: ") + File.Artifact.Identifier);
				}
				Packages.AddUnique(Package);
			}
		}
		// Every file was preflighted writable. Skip checkout and the package-selection dialog.
		if (FEditorFileUtils::PromptForCheckoutAndSave(Packages, false, false, nullptr, true, false) != FEditorFileUtils::PR_Success)
		{
			return Fail(OutError, TEXT("Not all migration packages were saved. The migration journal remains pending."));
		}
		for (const FRPGIdMigrationSaveFile& File : State->Files)
		{
			if (!RecordSaved(File.Filename, OutError))
			{
				return false;
			}
		}
	}
	return CheckReady(OutError);
}

bool FRPGIdMigrationSaveStore::RestoreOriginalFiles(FText& OutError)
{
	if (!InitializationError.IsEmpty())
	{
		OutError = InitializationError;
		return false;
	}
	for (const TStrongObjectPtr<URPGIdMigrationSaveState>& State : ReverseIterate(States))
	{
		if (State->bComplete || State->bCancelled)
		{
			continue;
		}
		for (int32 Index = 0; Index < State->Files.Num(); ++Index)
		{
			const FRPGIdMigrationSaveFile& File = State->Files[Index];
			if ((File.Artifact.Kind == ERPGIdReferenceMigrationArtifactKind::Package
				&& FindPackage(nullptr, *File.Artifact.Identifier)) || IFileManager::Get().IsReadOnly(*File.Filename)
				|| HashFile(BackupPath(State->Directory, Index)) != File.BeforeHash)
			{
				return Fail(OutError, TEXT("Recovery requires unloaded, writable packages and verified backups: ") + File.Filename);
			}
			const FString Current = HashFile(File.Filename);
			if (!Current.IsEmpty() && Current != File.BeforeHash && Current != File.SavedHash && Current != File.UndoSavedHash)
			{
				return Fail(OutError, TEXT("Recovery found an external file change; preserve it before manual recovery: ") + File.Filename);
			}
		}
		State->bForward = false;
		State->bRestoring = true;
		if (!State->Persist(OutError))
		{
			return false;
		}
		for (int32 Index = 0; Index < State->Files.Num(); ++Index)
		{
			const FRPGIdMigrationSaveFile& File = State->Files[Index];
			const FString Temporary = File.Filename + TEXT(".rpgrestore");
			const FString Backup = BackupPath(State->Directory, Index);
			if (IFileManager::Get().Copy(*Temporary, *Backup) != COPY_OK
				|| !IFileManager::Get().Move(*File.Filename, *Temporary, true, false, false, true)
				|| HashFile(File.Filename) != File.BeforeHash)
			{
				return Fail(OutError, TEXT("Recovery stopped; its journal remains resumable: ") + File.Filename);
			}
			if (File.Artifact.Kind == ERPGIdReferenceMigrationArtifactKind::ConfigFile && GConfig)
			{
				GConfig->UnloadFile(File.Filename);
				GConfig->LoadFile(File.Filename);
			}
		}
		if (State->Mode == ERPGIdReferenceMigrationMode::ReleasedMigration)
		{
			TArray<FRPGIdRedirect> Pending;
			if (!FRPGIdReferenceMigrationHandoff::ReadPending(Pending, OutError))
			{
				return false;
			}
			for (const FRPGIdRedirect& Redirect : Pending)
			{
				if (Redirect.OldId == State->OldId && Redirect.NewId == State->NewId
					&& !FRPGIdReferenceMigrationHandoff::RollbackStage(Redirect, true, OutError))
				{
					return false;
				}
			}
		}
		if (!State->Cancel(OutError))
		{
			return false;
		}
	}
	return CheckReady(OutError);
}

FText FRPGIdMigrationSaveStore::Describe() const
{
	if (!InitializationError.IsEmpty())
	{
		return InitializationError;
	}
	FString Text;
	for (const TStrongObjectPtr<URPGIdMigrationSaveState>& State : States)
	{
		if (State->bComplete || State->bCancelled)
		{
			continue;
		}
		Text += State->OldId.ToString() + TEXT(" -> ") + State->NewId.ToString()
			+ (State->bLive ? TEXT(" (pending save)\n") : TEXT(" (restart recovery required)\n"));
		for (const FRPGIdMigrationSaveFile& File : State->Files)
		{
			Text += File.Artifact.Identifier + TEXT("\n");
		}
	}
	return FText::FromString(Text.IsEmpty() ? TEXT("All RPG Id migration artifacts are saved.") : Text);
}

void FRPGIdMigrationSave::Register()
{
	if (!ProductionStore)
	{
		ProductionStore = MakeShared<FRPGIdMigrationSaveStore>(GetDirectory());
		SavedHandle = UPackage::PackageSavedWithContextEvent.AddStatic(&PackageSaved);
	}
}

void FRPGIdMigrationSave::Unregister()
{
	UPackage::PackageSavedWithContextEvent.Remove(SavedHandle);
	SavedHandle.Reset();
	ProductionStore.Reset();
}

bool FRPGIdMigrationSave::CheckReady(FText& OutError)
{
	const TSharedPtr<FRPGIdMigrationSaveStore> Store = GetStore();
	return Store ? Store->CheckReady(OutError)
		: Fail(OutError, TEXT("Migration save tracking is unavailable."));
}

TSharedPtr<FRPGIdMigrationSaveStore> FRPGIdMigrationSave::GetStore()
{
#if WITH_DEV_AUTOMATION_TESTS
	if (TestOverride) { return TestOverride; }
#endif
	return ProductionStore;
}

#if WITH_DEV_AUTOMATION_TESTS
TSharedPtr<FRPGIdMigrationSaveStore> FRPGIdMigrationSave::SetTestOverride(TSharedPtr<FRPGIdMigrationSaveStore> Store)
{
	TSharedPtr<FRPGIdMigrationSaveStore> Previous = TestOverride;
	TestOverride = MoveTemp(Store);
	return Previous;
}
#endif

FString FRPGIdMigrationSave::GetDirectory()
{
	return FPaths::ProjectSavedDir() / TEXT("IronicRPG/RPGIdMigrationSaves");
}
