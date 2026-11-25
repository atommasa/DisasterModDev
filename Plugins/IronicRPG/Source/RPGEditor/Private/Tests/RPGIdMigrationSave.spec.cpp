// Copyright Ironic Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "RPGIdMigrationSave.h"
#include "RPGIdReferenceMigrationApply.h"
#include "RPGIdReferenceMigrationWorkspace.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Characters/CharacterAsset.h"
#include "Abilities/AbilityAsset.h"

#include "Editor.h"
#include "HAL/FileManager.h"
#include "Misc/AutomationTest.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "ScopedTransaction.h"
#include "Misc/PackageName.h"
#include "Misc/Parse.h"
#include "UObject/SavePackage.h"
#include "UObject/UnrealType.h"

namespace
{
	struct FSaveFixture
	{
		FSaveFixture()
		{
			Root = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation/RPGIdMigrationSave")
				/ FGuid::NewGuid().ToString(EGuidFormats::Digits));
			IFileManager::Get().MakeDirectory(*Root, true);
			Plan.Mode = ERPGIdReferenceMigrationMode::DevelopmentRename;
			Plan.OldId = FRPGId(TEXT("i9001"));
			Plan.NewId = FRPGId(TEXT("i9002"));
			Plan.ExpectedOwner = FSoftObjectPath(TEXT("/Game/JournalTest.Owner"));
			for (int32 Index = 0; Index < 3; ++Index)
			{
				FRPGIdMigrationSaveFile File;
				File.Artifact.Kind = Index == 2 ? ERPGIdReferenceMigrationArtifactKind::ConfigFile
					: ERPGIdReferenceMigrationArtifactKind::Package;
				File.Artifact.Identifier = FString::Printf(TEXT("/Game/JournalFixture%d"), Index);
				File.Filename = Root / FString::Printf(TEXT("%d.fixture"), Index);
				FFileHelper::SaveStringToFile(TEXT("Before"), *File.Filename);
				Files.Add(File);
				Plan.RequiredArtifacts.Add(File.Artifact);
			}
			Store = MakeShared<FRPGIdMigrationSaveStore>(Root / TEXT("Journals"));
		}

		~FSaveFixture()
		{
			Store.Reset();
			IFileManager::Get().DeleteDirectory(*Root, false, true);
		}

		void Save(const int32 Index)
		{
			FFileHelper::SaveStringToFile(TEXT("After"), *Files[Index].Filename);
			FText Error;
			Store->RecordSaved(Files[Index].Filename, Error);
		}

		FString Root;
		FRPGIdReferenceMigrationPlan Plan;
		TArray<FRPGIdMigrationSaveFile> Files;
		TSharedPtr<FRPGIdMigrationSaveStore> Store;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGIdMigrationPartialSaveTest,
	"IronicRPG.RPGId.SaveMigration.SaveConvergence.PartialSaveRestartAndRecovery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRPGIdMigrationPartialSaveTest::RunTest(const FString& Parameters)
{
	FSaveFixture Fixture;
	FText Error;
	URPGIdMigrationSaveState* State = nullptr;
	TestTrue(TEXT("All artifacts are backed up before mutation"), Fixture.Store->Prepare(Fixture.Plan, Fixture.Files, State, Error));
	TestFalse(TEXT("Unsaved operation blocks identity and Release gate"), Fixture.Store->CheckReady(Error));
	Fixture.Save(0);
	TestFalse(TEXT("One saved package does not converge the whole operation"), Fixture.Store->CheckReady(Error));
	FRPGIdMigrationSaveStore Restarted(Fixture.Root / TEXT("Journals"));
	TestFalse(TEXT("Partial save remains blocked after reload"), Restarted.CheckReady(Error));
	TestFalse(TEXT("Reloaded journal cannot pretend lost live changes can be saved"), Restarted.SaveAll(Error));
	TestTrue(TEXT("Recovery restores every verified original file"), Restarted.RestoreOriginalFiles(Error));
	TestTrue(TEXT("Recovered files converge"), Restarted.CheckReady(Error));
	for (const FRPGIdMigrationSaveFile& File : Fixture.Files)
	{
		FString Text;
		FFileHelper::LoadFileToString(Text, *File.Filename);
		TestEqual(TEXT("Original bytes are restored"), Text, FString(TEXT("Before")));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGIdMigrationCompleteSaveTest,
	"IronicRPG.RPGId.SaveMigration.SaveConvergence.AllReceiptsAndUndoRedo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRPGIdMigrationCompleteSaveTest::RunTest(const FString& Parameters)
{
	FSaveFixture Fixture;
	FText Error;
	URPGIdMigrationSaveState* State = nullptr;
	TestTrue(TEXT("Journal prepare succeeds"), Fixture.Store->Prepare(Fixture.Plan, Fixture.Files, State, Error));
	{
		FScopedTransaction Transaction(FText::FromString(TEXT("Migration save fixture")));
		State->Enlist();
	}
	Fixture.Save(0);
	Fixture.Save(1);
	TestFalse(TEXT("Config is an independently required receipt"), Fixture.Store->CheckReady(Error));
	Fixture.Save(2);
	TestTrue(TEXT("All exact file receipts converge"), Fixture.Store->CheckReady(Error));
	TestTrue(TEXT("Undo transaction restores the journal direction"), GEditor->UndoTransaction());
	TestFalse(TEXT("Undo after save reopens pending convergence"), Fixture.Store->CheckReady(Error));
	for (const FRPGIdMigrationSaveFile& File : Fixture.Files)
	{
		FFileHelper::SaveStringToFile(TEXT("Before"), *File.Filename);
	}
	TestTrue(TEXT("Saving the undone direction converges"), Fixture.Store->CheckReady(Error));
	TestTrue(TEXT("Redo restores forward direction"), GEditor->RedoTransaction());
	TestFalse(TEXT("Redo requires forward files again"), Fixture.Store->CheckReady(Error));
	Fixture.Save(0);
	Fixture.Save(1);
	Fixture.Save(2);
	TestTrue(TEXT("Saving Redo converges"), Fixture.Store->CheckReady(Error));
	FRPGIdMigrationSaveStore Restarted(Fixture.Root / TEXT("Journals"));
	TestTrue(TEXT("Fully saved operation stays complete after restart"), Restarted.CheckReady(Error));
	GEditor->UndoTransaction();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGIdMigrationRecoveryConflictTest,
	"IronicRPG.RPGId.SaveMigration.SaveConvergence.ExternalChangeAndCorruptJournalFailClosed",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRPGIdMigrationRecoveryConflictTest::RunTest(const FString& Parameters)
{
	FSaveFixture Fixture;
	FText Error;
	URPGIdMigrationSaveState* State = nullptr;
	TestTrue(TEXT("Journal prepare succeeds"), Fixture.Store->Prepare(Fixture.Plan, Fixture.Files, State, Error));
	Fixture.Save(0);
	FFileHelper::SaveStringToFile(TEXT("External edit"), *Fixture.Files[1].Filename);
	FRPGIdMigrationSaveStore Restarted(Fixture.Root / TEXT("Journals"));
	TestFalse(TEXT("Recovery refuses external data loss"), Restarted.RestoreOriginalFiles(Error));
	FString Text;
	FFileHelper::LoadFileToString(Text, *Fixture.Files[0].Filename);
	TestEqual(TEXT("Recovery preflights all files before changing the first"), Text, FString(TEXT("After")));
	TArray<FString> Journals;
	IFileManager::Get().FindFilesRecursive(Journals, *(Fixture.Root / TEXT("Journals")), TEXT("journal.bin"), true, false);
	TestEqual(TEXT("One journal is present"), Journals.Num(), 1);
	FFileHelper::SaveStringToFile(TEXT("Corrupt"), *Journals[0]);
	FRPGIdMigrationSaveStore Corrupt(Fixture.Root / TEXT("Journals"));
	TestFalse(TEXT("Corrupt journal blocks future operations"), Corrupt.CheckReady(Error));
	TestFalse(TEXT("Corrupt journal cannot authorize restoration"), Corrupt.RestoreOriginalFiles(Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGIdMigrationRealSaveTest,
	"IronicRPG.RPGId.SaveMigration.SaveConvergence.ProductionApplyAndSaveAllPackages",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRPGIdMigrationRealSaveTest::RunTest(const FString& Parameters)
{
	FSaveFixture Fixture;
	const FString Suffix = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	const FString OwnerRoot = TEXT("/Game/DataAssets/Character/MigrationSave_") + Suffix;
	const FString ReferenceRoot = TEXT("/Game/DataAssets/Ability/MigrationSave_") + Suffix;
	UPackage* OwnerPackage = CreatePackage(*(OwnerRoot + TEXT("/Owner")));
	UPackage* ReferencePackage = CreatePackage(*(ReferenceRoot + TEXT("/Reference")));
	UCharacterAsset* Owner = NewObject<UCharacterAsset>(OwnerPackage, TEXT("Owner"), RF_Public | RF_Standalone | RF_Transactional);
	UAbilityAsset* Reference = NewObject<UAbilityAsset>(ReferencePackage, TEXT("Reference"), RF_Public | RF_Standalone | RF_Transactional);
	FProperty* IdProperty = FindFProperty<FProperty>(URPGPrimaryAsset::StaticClass(), TEXT("Id"));
	FProperty* CharactersProperty = FindFProperty<FProperty>(UAbilityAsset::StaticClass(), TEXT("AllowedCharacters"));
	const FRPGId Old(TEXT("c9761"));
	const FRPGId New(TEXT("c9762"));
	*IdProperty->ContainerPtrToValuePtr<FRPGId>(Owner) = Old;
	*IdProperty->ContainerPtrToValuePtr<FRPGId>(Reference) = FRPGId(TEXT("a9763"));
	TSet<FRPGId>& Characters = *CharactersProperty->ContainerPtrToValuePtr<TSet<FRPGId>>(Reference);
	Characters.Add(Old);
	FAssetRegistryModule::AssetCreated(Owner);
	FAssetRegistryModule::AssetCreated(Reference);
	const FString OwnerFile = FPackageName::LongPackageNameToFilename(OwnerPackage->GetName(), FPackageName::GetAssetPackageExtension());
	const FString ReferenceFile = FPackageName::LongPackageNameToFilename(ReferencePackage->GetName(), FPackageName::GetAssetPackageExtension());
	FSavePackageArgs SaveArgs;
	SaveArgs.TopLevelFlags = RF_Public | RF_Standalone;
	SaveArgs.SaveFlags = SAVE_NoError;
	TestTrue(TEXT("Owner baseline is saved"), UPackage::SavePackage(OwnerPackage, Owner, *OwnerFile, SaveArgs));
	TestTrue(TEXT("Reference baseline is saved"), UPackage::SavePackage(ReferencePackage, Reference, *ReferenceFile, SaveArgs));
	FRPGIdReferenceMigrationPlan Plan;
	Plan.Mode = ERPGIdReferenceMigrationMode::DevelopmentRename;
	Plan.OldId = Old;
	Plan.NewId = New;
	Plan.ExpectedOwner = FSoftObjectPath(Owner);
	FRPGIdReferenceMigrationEdit Edit;
	Edit.Source = FSoftObjectPath(Reference).ToString();
	Edit.PropertyPath = TEXT("AllowedCharacters{0}");
	Edit.ExpectedValue = Old;
	Edit.ReplacementValue = New;
	Edit.Artifact = {ERPGIdReferenceMigrationArtifactKind::Package, ReferencePackage->GetName()};
	Plan.Edits = {Edit};
	Plan.RequiredArtifacts = {Edit.Artifact, {ERPGIdReferenceMigrationArtifactKind::Package, OwnerPackage->GetName()}};
	TUniquePtr<IRPGIdReferenceMigrationApplyWorkspace> Workspace =
		RPGIdReferenceMigrationPrivate::CreateProductionWorkspace({}, Fixture.Store);
	const FRPGIdReferenceMigrationApplyResult Applied = FRPGIdReferenceMigrationApplier::ApplyPrepared(Plan, Plan, *Workspace);
	TestTrue(*Applied.Message.ToString(), Applied.IsSuccess());
	TestEqual(TEXT("Owner changes in the same transaction"), Owner->GetId(), New);
	TestTrue(TEXT("Reference is rewritten"), Characters.Contains(New));
	FText Error;
	TestFalse(TEXT("Real dirty packages keep the journal pending"), Fixture.Store->CheckReady(Error));
	TestTrue(*Error.ToString(), Fixture.Store->SaveAll(Error));
	TestFalse(TEXT("Owner is saved"), OwnerPackage->IsDirty());
	TestFalse(TEXT("Reference is saved"), ReferencePackage->IsDirty());
	Workspace.Reset();
	TestTrue(TEXT("Undo after saving is available"), GEditor->UndoTransaction());
	TestEqual(TEXT("Undo restores owner Id"), Owner->GetId(), Old);
	TestFalse(TEXT("Undo after saving reopens required package saves"), Fixture.Store->CheckReady(Error));
	TestTrue(TEXT("Save All converges real Undo despite package byte changes"), Fixture.Store->SaveAll(Error));
	TestTrue(TEXT("Redo after saving Undo is available"), GEditor->RedoTransaction());
	TestTrue(TEXT("Save All converges Redo"), Fixture.Store->SaveAll(Error));
	FRPGIdMigrationSaveStore Restarted(Fixture.Root / TEXT("Journals"));
	TestTrue(TEXT("Completed real packages stay converged on journal reload"), Restarted.CheckReady(Error));
	GEditor->UndoTransaction();
	FAssetRegistryModule::AssetDeleted(Reference);
	FAssetRegistryModule::AssetDeleted(Owner);
	Reference->ClearFlags(RF_Public | RF_Standalone);
	Owner->ClearFlags(RF_Public | RF_Standalone);
	Reference->SetFlags(RF_Transient);
	Owner->SetFlags(RF_Transient);
	ReferencePackage->SetDirtyFlag(false);
	OwnerPackage->SetDirtyFlag(false);
	IFileManager::Get().DeleteDirectory(*FPackageName::LongPackageNameToFilename(OwnerRoot), false, true);
	IFileManager::Get().DeleteDirectory(*FPackageName::LongPackageNameToFilename(ReferenceRoot), false, true);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGIdMigrationCrossProcessTest,
	"IronicRPG.RPGId.SaveMigration.SaveConvergence.IndependentProcessRecovery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRPGIdMigrationCrossProcessTest::RunTest(const FString& Parameters)
{
	FString Phase;
	if (!FParse::Value(FCommandLine::Get(), TEXT("RPGIdMigrationSavePhase="), Phase))
	{
		return true;
	}
	const FString Root = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir()
		/ TEXT("Automation/RPGIdMigrationSave/IndependentProcess"));
	const FString JournalRoot = Root / TEXT("Journals");
	FText Error;
	if (Phase == TEXT("Write"))
	{
		TestFalse(TEXT("Independent fixture must not already exist"), IFileManager::Get().DirectoryExists(*Root));
		if (IFileManager::Get().DirectoryExists(*Root))
		{
			return false;
		}
		IFileManager::Get().MakeDirectory(*Root, true);
		FRPGIdReferenceMigrationPlan Plan;
		Plan.Mode = ERPGIdReferenceMigrationMode::DevelopmentRename;
		Plan.OldId = FRPGId(TEXT("i9997"));
		Plan.NewId = FRPGId(TEXT("i9998"));
		TArray<FRPGIdMigrationSaveFile> Files;
		for (int32 Index = 0; Index < 2; ++Index)
		{
			FRPGIdMigrationSaveFile File;
			File.Artifact.Identifier = FString::Printf(TEXT("/Game/IndependentFixture%d"), Index);
			File.Filename = Root / FString::Printf(TEXT("%d.fixture"), Index);
			FFileHelper::SaveStringToFile(TEXT("Original"), *File.Filename);
			Files.Add(File);
			Plan.RequiredArtifacts.Add(File.Artifact);
		}
		FRPGIdMigrationSaveStore Store(JournalRoot);
		URPGIdMigrationSaveState* State = nullptr;
		TestTrue(TEXT("Prepare persisted operation"), Store.Prepare(Plan, Files, State, Error));
		FFileHelper::SaveStringToFile(TEXT("Partially saved"), *Files[0].Filename);
		TestTrue(TEXT("Persist one save receipt"), Store.RecordSaved(Files[0].Filename, Error));
		TestFalse(TEXT("First process leaves a blocked partial save"), Store.CheckReady(Error));
		return true;
	}
	if (Phase != TEXT("Read"))
	{
		AddError(TEXT("Expected RPGIdMigrationSavePhase=Write or Read."));
		return false;
	}
	FRPGIdMigrationSaveStore Store(JournalRoot);
	TestFalse(TEXT("Independent second process detects partial save"), Store.CheckReady(Error));
	TestTrue(TEXT("Independent process can restore backups"), Store.RestoreOriginalFiles(Error));
	TestTrue(TEXT("Recovery is fully converged"), Store.CheckReady(Error));
	IFileManager::Get().DeleteDirectory(*Root, false, true);
	return true;
}

#endif
