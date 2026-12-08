// Copyright Ironic Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "SRPGIdClaimEditor.h"
#include "RPGIdClaimSnapshot.h"
#include "RPGIdCategoryService.h"
#include "RPGIdMigrationSave.h"
#include "RPGIdMigrationSaveUI.h"
#include "RPGIdReferenceMigrationHandoff.h"
#include "Abilities/AbilityAsset.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Characters/CharacterAsset.h"
#include "Characters/CharacterAppearanceAsset.h"
#include "Editor.h"
#include "HAL/FileManager.h"
#include "HAL/IConsoleManager.h"
#include "Items/ItemAsset.h"
#include "Levels/GameZoneAsset.h"
#include "Levels/MapMarkerTypeAsset.h"
#include "Misc/AutomationTest.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "UObject/SavePackage.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"
#include "Widgets/IToolTip.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SEditableTextBox.h"
#include "Widgets/Text/STextBlock.h"

namespace DevelopmentRenameAuthoring
{
	void SetId(URPGPrimaryAsset& Asset, const FRPGId& Id)
	{
		FindFProperty<FProperty>(URPGPrimaryAsset::StaticClass(), TEXT("Id"))->ContainerPtrToValuePtr<FRPGId>(&Asset)->Id = Id.Id;
	}

	FString Label(const TSharedRef<SWidget>& Widget)
	{
		if (Widget->GetType() == TEXT("STextBlock"))
		{
			return StaticCastSharedRef<STextBlock>(Widget)->GetText().ToString();
		}
		FChildren* Children = Widget->GetAllChildren();
		for (int32 Index = 0; Children && Index < Children->Num(); ++Index)
		{
			const FString Text = Label(Children->GetChildAt(Index));
			if (!Text.IsEmpty()) { return Text; }
		}
		return {};
	}

	TSharedPtr<SButton> Button(const TSharedRef<SWidget>& Widget, const FString& Text)
	{
		if (Widget->GetType() == TEXT("SButton") && Label(Widget) == Text)
		{
			return StaticCastSharedRef<SButton>(Widget);
		}
		FChildren* Children = Widget->GetAllChildren();
		for (int32 Index = 0; Children && Index < Children->Num(); ++Index)
		{
			if (auto Found = Button(Children->GetChildAt(Index), Text)) { return Found; }
		}
		return nullptr;
	}

	TSharedPtr<SEditableTextBox> Draft(const TSharedRef<SWidget>& Widget)
	{
		if (Widget->GetType() == TEXT("SEditableTextBox")) { return StaticCastSharedRef<SEditableTextBox>(Widget); }
		FChildren* Children = Widget->GetAllChildren();
		for (int32 Index = 0; Children && Index < Children->Num(); ++Index)
		{
			if (auto Found = Draft(Children->GetChildAt(Index))) { return Found; }
		}
		return nullptr;
	}

	TSharedPtr<SWidget> FindWidget(const TSharedRef<SWidget>& Widget, TFunctionRef<bool(const TSharedRef<SWidget>&)> Matches)
	{
		if (Matches(Widget)) { return Widget; }
		FChildren* Children = Widget->GetAllChildren();
		for (int32 Index = 0; Children && Index < Children->Num(); ++Index)
		{
			if (auto Found = FindWidget(Children->GetChildAt(Index), Matches)) { return Found; }
		}
		return nullptr;
	}

	struct FFixture
	{
	public:
		FFixture()
		{
			AuditMode = IConsoleManager::Get().FindConsoleVariable(TEXT("rpg.IdReferenceAudit.Mode"));
			PreviousMode = AuditMode->GetInt();
			AuditMode->Set(1, ECVF_SetByConsole);
			Suffix = TEXT("RenameAuthoring_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
			Root = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation/RPGIdMigrationSave") / Suffix);
			CategoryStore = MakeUnique<FRPGIdCategoryStore>(Root / TEXT("Categories.ini"));
			FString CategoryError;
			CategoryStore->Reload(CategoryError);
			PreviousCategoryStore = FRPGIdCategoryStore::SetTestOverride(CategoryStore.Get());
			Store = MakeShared<FRPGIdMigrationSaveStore>(Root / TEXT("Journals"));
			PreviousStore = FRPGIdMigrationSave::SetTestOverride(Store);
			Owner.Reset(Create<UCharacterAsset>(TEXT("Character"), TEXT("Owner")));
			Reference.Reset(Create<UAbilityAsset>(TEXT("Ability"), TEXT("Reference")));
			Old = FRPGIdClaimEditor::Suggest({{Owner.Get()}, {}, FRPGId(TEXT("c9700"))}).SuggestedId;
			SetId(*Owner, Old);
			SetId(*Reference, FRPGIdClaimEditor::Suggest({{Reference.Get()}, {}, FRPGId(TEXT("a9700"))}).SuggestedId);
			Characters().Add(Old);
			Save(*Owner);
			Save(*Reference);
			New = FRPGIdClaimEditor::Suggest({{Owner.Get()}, Old, FRPGId(TEXT("c9800"))}).SuggestedId;
		}

		~FFixture()
		{
			FRPGIdMigrationSave::SetTestOverride(PreviousStore);
			FRPGIdCategoryStore::SetTestOverride(PreviousCategoryStore);
			for (URPGPrimaryAsset* Asset : {static_cast<URPGPrimaryAsset*>(Reference.Get()), static_cast<URPGPrimaryAsset*>(Owner.Get())})
			{
				UPackage* Package = Asset->GetPackage();
				FAssetRegistryModule::AssetDeleted(Asset);
				Asset->ClearFlags(RF_Public | RF_Standalone);
				Asset->SetFlags(RF_Transient);
				Package->SetDirtyFlag(false);
				const FString Directory = FPaths::GetPath(FPackageName::LongPackageNameToFilename(Package->GetName()));
				IFileManager::Get().DeleteDirectory(*Directory, false, true);
			}
			Store.Reset();
			IFileManager::Get().DeleteDirectory(*Root, false, true);
			AuditMode->Set(PreviousMode, ECVF_SetByConsole);
		}

		TSet<FRPGId>& Characters() const
		{
			return *FindFProperty<FProperty>(UAbilityAsset::StaticClass(), TEXT("AllowedCharacters"))
				->ContainerPtrToValuePtr<TSet<FRPGId>>(Reference.Get());
		}

		FRPGIdReferenceMigrationRequest Request() const { return {Old, New, FSoftObjectPath(Owner.Get())}; }

		bool Save(URPGPrimaryAsset& Asset)
		{
			const FString Filename = FPackageName::LongPackageNameToFilename(Asset.GetPackage()->GetName(),
				FPackageName::GetAssetPackageExtension());
			FSavePackageArgs Args;
			Args.TopLevelFlags = RF_Public | RF_Standalone;
			Args.SaveFlags = SAVE_NoError;
			const bool bSaved = UPackage::SavePackage(Asset.GetPackage(), &Asset, *Filename, Args);
			IAssetRegistry::GetChecked().ScanModifiedAssetFiles({Filename});
			return bSaved;
		}

	private:
		template <typename AssetType>
		AssetType* Create(const FString& Type, const FString& Name)
		{
			UPackage* Package = CreatePackage(*(TEXT("/Game/DataAssets/") + Type / Suffix / Name));
			AssetType* Asset = NewObject<AssetType>(Package, *Name, RF_Public | RF_Standalone | RF_Transactional);
			FAssetRegistryModule::AssetCreated(Asset);
			Package->SetDirtyFlag(false);
			return Asset;
		}

	public:
		FString Suffix;
		FString Root;
		TStrongObjectPtr<UCharacterAsset> Owner;
		TStrongObjectPtr<UAbilityAsset> Reference;
		FRPGId Old;
		FRPGId New;
		TSharedPtr<FRPGIdMigrationSaveStore> Store;
		TSharedPtr<FRPGIdMigrationSaveStore> PreviousStore;
		IConsoleVariable* AuditMode = nullptr;
		int32 PreviousMode = 0;
		TUniquePtr<FRPGIdCategoryStore> CategoryStore;
		FRPGIdCategoryStore* PreviousCategoryStore = nullptr;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGIdDevelopmentRenameWidgetTest,
	"IronicRPG.RPGId.SaveMigration.DevelopmentAuthoring.RealClaimWidgetPreviewCancelApplySaveAndUndo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRPGIdDevelopmentRenameWidgetTest::RunTest(const FString& Parameters)
{
	using namespace DevelopmentRenameAuthoring;
	FFixture Fixture;
	if (!TestTrue(TEXT("Fixture uses distinct unused Ids"), Fixture.Old.IsValid() && Fixture.New.IsValid() && Fixture.Old != Fixture.New))
	{
		return false;
	}
	TArray<FRPGIdRedirect> RedirectsBefore;
	FText Error;
	TestTrue(TEXT("Read existing redirect handoff"), FRPGIdReferenceMigrationHandoff::ReadPending(RedirectsBefore, Error));
	const auto OwnerOnly = FRPGIdClaimEditor::Preview({{Fixture.Owner.Get()}, Fixture.Old, Fixture.New});
	TestEqual(TEXT("Owner-only writer still refuses referenced changes"), OwnerOnly.Code, ERPGIdClaimResult::ReferencesUnsupported);
	{
		const TSharedRef<SRPGIdClaimEditor> Presentation = SNew(SRPGIdClaimEditor).Owners({Fixture.Owner.Get()});
		const auto HasInlineText = [&Presentation](const TCHAR* Text)
		{
			return FindWidget(Presentation, [Text](const TSharedRef<SWidget>& Child)
			{
				return Child->GetType() == TEXT("STextBlock") && StaticCastSharedRef<STextBlock>(Child)->GetText().ToString().Contains(Text);
			}).IsValid();
		};
		const auto Help = FindWidget(Presentation, [](const TSharedRef<SWidget>& Child) { return Child->GetTag() == TEXT("RPGIdClaimHelp"); });
		const TSharedPtr<IToolTip> HelpTip = Help ? Help->GetToolTip() : nullptr;
		TestTrue(TEXT("The compact status preserves the ownership audit result"), HasInlineText(TEXT("No owner collision.")));
		TestFalse(TEXT("Claim workflow guidance is not rendered inline"), HasInlineText(TEXT("Apply Migration")));
		const FString HelpText = HelpTip ? Label(HelpTip->GetContentWidget()) : FString();
		TestTrue(TEXT("The help tooltip explains rename and migration"),
			HelpText.Contains(TEXT("Apply Rename")) && HelpText.Contains(TEXT("Apply Migration")));
		const auto Change = Button(Presentation, TEXT("Change Id"));
		const auto Input = Draft(Presentation);
		if (!TestTrue(TEXT("The Claim panel can show a draft"), Change && Input)) { return false; }
		Change->SimulateClick();
		Input->SetText(FText::FromName(Fixture.New.Id));
		Presentation->SlatePrepass();
		TestTrue(TEXT("The draft shows a short next action"), HasInlineText(TEXT("Draft changed. Run Check.")));
		TestTrue(TEXT("Help remains available while editing"), HelpTip && !HelpTip->IsEmpty());
	}
	TSharedRef<SRPGIdClaimEditor> Widget = SNew(SRPGIdClaimEditor).Owners({Fixture.Owner.Get()});
	auto Change = Button(Widget, TEXT("Change Id"));
	if (!TestTrue(TEXT("Change entry is enabled"), Change.IsValid() && Change->IsEnabled())) { return false; }
	Change->SimulateClick();
	auto Input = Draft(Widget);
	if (!TestTrue(TEXT("Draft field exists"), Input.IsValid())) { return false; }
	Input->SetText(FText::FromName(Fixture.New.Id));
	Button(Widget, TEXT("Check"))->SimulateClick();
	auto Apply = Button(Widget, TEXT("Apply Rename"));
	if (!TestTrue(TEXT("Complete referenced Preview offers Apply Rename"), Apply.IsValid() && Apply->IsEnabled())) { return false; }
	TestFalse(TEXT("Preview leaves owner clean"), Fixture.Owner->GetPackage()->IsDirty());
	TestFalse(TEXT("Preview leaves reference clean"), Fixture.Reference->GetPackage()->IsDirty());
	Apply->SimulateClick();
	TestEqual(TEXT("Default No confirmation does not mutate owner"), Fixture.Owner->GetId(), Fixture.Old);
	TestTrue(TEXT("Default No preserves references"), Fixture.Characters().Contains(Fixture.Old));
	Button(Widget, TEXT("Cancel"))->SimulateClick();
	TestTrue(TEXT("Cancel creates no pending save journal"), Fixture.Store->CheckReady(Error));
	Widget = SNew(SRPGIdClaimEditor).Owners({Fixture.Owner.Get()})
		.ConfirmRename(FConfirmRPGIdRename::CreateLambda([this](const FText& Warning)
		{
			TestTrue(TEXT("Confirmation names config effects"), Warning.ToString().Contains(TEXT("config references are written")));
			return true;
		}));
	Button(Widget, TEXT("Change Id"))->SimulateClick();
	Input = Draft(Widget);
	Input->SetText(FText::FromName(Fixture.New.Id));
	Button(Widget, TEXT("Check"))->SimulateClick();
	Input->SetText(FText::FromString(TEXT("cBAD")));
	Widget->SlatePrepass();
	TestFalse(TEXT("Typing invalidates the actionable Preview"), Button(Widget, TEXT("Apply"))->IsEnabled());
	Input->SetText(FText::FromName(Fixture.New.Id));
	Button(Widget, TEXT("Check"))->SimulateClick();
	Button(Widget, TEXT("Apply Rename"))->SimulateClick();
	TestEqual(TEXT("Confirmed UI Apply changes owner"), Fixture.Owner->GetId(), Fixture.New);
	TestTrue(TEXT("Confirmed UI Apply updates the stored reference"), Fixture.Characters().Contains(Fixture.New));
	TestFalse(TEXT("Old reference no longer remains"), Fixture.Characters().Contains(Fixture.Old));
	TestTrue(TEXT("Owner waits for explicit saving"), Fixture.Owner->GetPackage()->IsDirty());
	const auto Saves = Button(Widget, TEXT("Open RPGId Manager"));
	if (Saves) { Saves->UpdateAllAttributes(); }
	TestTrue(TEXT("Applied UI exposes the save workflow"), Saves.IsValid() && Saves->GetVisibility() == EVisibility::Visible);
	TArray<FRPGIdRedirect> RedirectsAfter;
	FRPGIdReferenceMigrationHandoff::ReadPending(RedirectsAfter, Error);
	TestEqual(TEXT("Development UI Apply adds no Release redirect"), RedirectsAfter.Num(), RedirectsBefore.Num());
	TestFalse(TEXT("Pending save gate is active"), Fixture.Store->CheckReady(Error));
	const auto SavePanel = FRPGIdMigrationSaveUI::CreateContent();
	const auto SaveButton = Button(SavePanel, TEXT("Save All Migration Packages"));
	if (!TestTrue(TEXT("The integrated save panel has the save action"), SaveButton.IsValid())) { return false; }
	SaveButton->SimulateClick();
	TestTrue(TEXT("The integrated save action converges the confirmed UI operation"), Fixture.Store->CheckReady(Error));
	TestTrue(TEXT("One Undo restores the entire operation"), GEditor->UndoTransaction());
	TestEqual(TEXT("Undo restores owner"), Fixture.Owner->GetId(), Fixture.Old);
	TestTrue(TEXT("Undo restores reference"), Fixture.Characters().Contains(Fixture.Old));
	TestTrue(TEXT("Undo can be saved"), Fixture.Store->SaveAll(Error));
	TestTrue(TEXT("Redo restores the entire operation"), GEditor->RedoTransaction());
	TestEqual(TEXT("Redo restores owner"), Fixture.Owner->GetId(), Fixture.New);
	TestTrue(TEXT("Redo restores reference"), Fixture.Characters().Contains(Fixture.New));
	TestTrue(TEXT("Redo can be saved"), Fixture.Store->SaveAll(Error));
	GEditor->UndoTransaction();
	Fixture.Store->SaveAll(Error);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGIdDevelopmentRenameGuardTest,
	"IronicRPG.RPGId.SaveMigration.DevelopmentAuthoring.CommonAuthoringGuardsAndStalePreview",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRPGIdDevelopmentRenameGuardTest::RunTest(const FString& Parameters)
{
	using namespace DevelopmentRenameAuthoring;
	FFixture Fixture;
	FRPGIdReferenceMigrationWorkflow Workflow;
	const auto Ready = Workflow.Preview(Fixture.Request());
	if (!TestTrue(*Ready.Context.ToString(), Ready.CanApply())) { return false; }
	FRPGIdReferenceMigrationRequest Invalid = Fixture.Request();
	Invalid.NewId = FRPGId(TEXT("c1"));
	TestFalse(TEXT("Known prefix with wrong numeric length is blocked"), Workflow.Preview(Invalid).CanApply());
	Invalid.NewId = FRPGId(TEXT("i1234"));
	TestFalse(TEXT("Cross-type rename is blocked"), Workflow.Preview(Invalid).CanApply());
	Fixture.Reference->MarkPackageDirty();
	TestFalse(TEXT("Dirty reference invalidates ready Apply"), Workflow.Apply(Ready).Code == ERPGIdReferenceMigrationWorkflowCode::Applied);
	TestEqual(TEXT("Rejected Apply preserves owner"), Fixture.Owner->GetId(), Fixture.Old);
	Fixture.Reference->GetPackage()->SetDirtyFlag(false);
	{
		TGuardValue<bool> Playing(GIsPlayInEditorWorld, true);
		TestFalse(TEXT("Migration cannot bypass the play gate"), Workflow.Preview(Fixture.Request()).CanApply());
	}
	Invalid = Fixture.Request();
	Invalid.NewId = {};
	TestFalse(TEXT("Clear does not become reference rename"), Workflow.Preview(Invalid).CanApply());
	FText Error;
	TestTrue(TEXT("Rejected operations leave no save journal"), Fixture.Store->CheckReady(Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGIdDevelopmentRenameOwnerTypesTest,
	"IronicRPG.RPGId.SaveMigration.DevelopmentAuthoring.RegisteredOrdinaryTypesAndGameZoneExclusion",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRPGIdDevelopmentRenameOwnerTypesTest::RunTest(const FString& Parameters)
{
	using namespace DevelopmentRenameAuthoring;
	for (UClass* Class : {UItemAsset::StaticClass(), UCharacterAsset::StaticClass(), UCharacterAppearanceAsset::StaticClass(),
		UAbilityAsset::StaticClass(), UMapMarkerTypeAsset::StaticClass(), UGameZoneAsset::StaticClass()})
	{
		const URPGPrimaryAsset* Default = Class->GetDefaultObject<URPGPrimaryAsset>();
		const FString Name = TEXT("RenameEligibility_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		UPackage* Package = CreatePackage(*(TEXT("/Game/DataAssets/") + Default->GetAssetType().ToString() / Name));
		URPGPrimaryAsset* Asset = NewObject<URPGPrimaryAsset>(Package, Class, *Name, RF_Public | RF_Standalone | RF_Transactional);
		FAssetRegistryModule::AssetCreated(Asset);
		const FString Prefix = Asset->GetAssetIdPrefix().ToString();
		const FRPGId Old(*(Prefix + TEXT("9798")));
		const FRPGId New(*(Prefix + TEXT("9799")));
		SetId(*Asset, Old);
		Package->SetDirtyFlag(false);
		const auto Check = RPGIdClaimPrivate::PreflightReferenceRename({{Asset}, Old, New});
		TestTrue(*FString::Printf(TEXT("%s uses registered authoring gates: %s"), *Class->GetName(), *Check.Message.ToString()),
			Check.CanApply());
		if (Class == UGameZoneAsset::StaticClass())
		{
			FRPGIdReferenceMigrationWorkflow Workflow;
			const auto Preview = Workflow.Preview({Old, New, FSoftObjectPath(Asset)});
			TestFalse(TEXT("GameZone retains its coordinator rather than Development Rename"), Preview.IsApplicable());
		}
		TestFalse(TEXT("Owner eligibility checks do not dirty assets"), Package->IsDirty());
		FAssetRegistryModule::AssetDeleted(Asset);
		Asset->ClearFlags(RF_Public | RF_Standalone);
		Asset->SetFlags(RF_Transient);
	}
	return true;
}

#endif
