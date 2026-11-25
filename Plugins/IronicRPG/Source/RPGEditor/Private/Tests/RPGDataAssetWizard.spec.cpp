// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS

#include "RPGDataAssetWizard.h"
#include "SRPGDataAssetWizard.h"
#include "RPGIdClaimEditor.h"
#include "RPGIdCategoryService.h"
#include "Assets/RPGAssetManager.h"
#include "Assets/RPGPrimaryAsset.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Characters/CharacterAsset.h"
#include "ContentBrowserDataMenuContexts.h"
#include "HAL/FileManager.h"
#include "Items/ItemAsset.h"
#include "Misc/AutomationTest.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "ToolMenus.h"

namespace RPGWizardTests
{
	FRPGWizardRequest Request(FName Type = TEXT("Item"))
	{
		return { { TEXT("/Game/UI") }, Type, TEXT("WizardTest_") + FGuid::NewGuid().ToString(EGuidFormats::Digits), {}, {} };
	}

	FRPGIdClaimResult Suggest(URPGPrimaryAsset* Owner)
	{
		auto& Store = FRPGIdCategoryStore::Get();
		TArray<FRPGIdCategoryScope> Scopes;
		FString Error;
		Store.ListScopes(Owner->GetAssetType(), Scopes, Error);
		for (const auto& Scope : Scopes)
		{
			const FRPGIdCategorySelection Selection{ Scope.Kind, Scope.CategoryKey, Store.GetRevision() };
			const auto Result = FRPGIdClaimEditor::Suggest({ { Owner }, {}, {} }, &Selection);
			if (Result.SuggestedId.IsValid()) { return Result; }
		}
		return FRPGIdClaimEditor::Suggest({ { Owner }, {}, {} });
	}

	struct FCreatedAssets
	{
	public:
		~FCreatedAssets()
		{
			for (URPGPrimaryAsset* Asset : Assets)
			{
				UPackage* Package = Asset->GetOutermost();
				const FString PackageName = Package->GetName();
				const FString Filename = FPaths::ConvertRelativePathToFull(
					FPackageName::LongPackageNameToFilename(PackageName, FPackageName::GetAssetPackageExtension()));
				FAssetRegistryModule::AssetDeleted(Asset);
				Asset->ClearFlags(RF_Public | RF_Standalone);
				Asset->SetFlags(RF_Transient);
				Asset->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional);
				Package->SetDirtyFlag(false);
				const FString AllowedRoot = FPaths::ConvertRelativePathToFull(FPaths::ProjectContentDir() / TEXT("DataAssets/Item/"));
				if (Filename.StartsWith(AllowedRoot) && FPaths::GetBaseFilename(Filename).StartsWith(TEXT("DA_WizardTest_")))
				{
					IFileManager::Get().Delete(*Filename, false, true);
				}
			}
		}

	public:
		TArray<URPGPrimaryAsset*> Assets;
	};

	TSharedPtr<SWidget> FindCombo(const TSharedRef<SWidget>& Widget)
	{
		if (Widget->GetTypeAsString().StartsWith(TEXT("SComboBox"))) { return Widget; }
		FChildren* Children = Widget->GetAllChildren();
		for (int32 Index = 0; Children && Index < Children->Num(); ++Index)
		{
			if (auto Found = FindCombo(Children->GetChildAt(Index))) { return Found; }
		}
		return nullptr;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGWizardContextTest, "IronicRPG.RPGId.Wizard.ContextAndRouting",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRPGWizardContextTest::RunTest(const FString& Parameters)
{
	using namespace RPGWizardTests;
	for (const FString& Path : { FString(TEXT("/Game/DataAssets/Character")), FString(TEXT("/All/Game/DataAssets/Character/Enemies/")) })
	{
		const auto Context = FRPGDataAssetWizard::ResolveContext({ Path });
		TestTrue(TEXT("A recognized type folder is supported"), Context.Error.IsEmpty());
		TestEqual(TEXT("The folder locks the AssetType"), Context.LockedType, FName(TEXT("Character")));
		TestEqual(TEXT("Only the matching type is offered"), Context.AvailableTypes.Num(), 1);
		auto Input = Request(TEXT("Character"));
		Input.SourcePaths = { Path };
		Input.AssetName = TEXT("PDA_Example");
		FRPGWizardPlan Plan;
		FText Error;
		TestTrue(TEXT("The locked type can be planned"), FRPGDataAssetWizard::BuildPlan(Input, Plan, Error));
		TestEqual(TEXT("Subfolders always route to the AssetType root"), Plan.Folder, FString(TEXT("/Game/DataAssets/Character")));
		TestEqual(TEXT("Legacy names receive the current DA_ prefix"), Plan.Name, FString(TEXT("DA_Example")));
		TestTrue(TEXT("The destination class matches the type"), Plan.Class.Get() == UCharacterAsset::StaticClass());
		Input.AssetType = TEXT("Ability");
		TestFalse(TEXT("Creation cannot bypass the locked dropdown"), FRPGDataAssetWizard::BuildPlan(Input, Plan, Error));
	}
	for (const FString& Path : { FString(TEXT("/Game/DataAssets")), FString(TEXT("/Game/UI")), FString(TEXT("/Game/DataAssetsBackup/Character")) })
	{
		const auto Context = FRPGDataAssetWizard::ResolveContext({ Path });
		TestTrue(TEXT("Generic folders allow type selection"), Context.Error.IsEmpty() && Context.LockedType.IsNone());
		TestTrue(TEXT("Multiple supported types are offered"), Context.AvailableTypes.Num() >= 6);
	}
	TestFalse(TEXT("Conflicting type folders are rejected"),
		FRPGDataAssetWizard::ResolveContext({ TEXT("/Game/DataAssets/Character"), TEXT("/Game/DataAssets/Ability") }).Error.IsEmpty());
	TestEqual(TEXT("A typed folder still constrains a mixed generic selection"),
		FRPGDataAssetWizard::ResolveContext({ TEXT("/Game/UI"), TEXT("/Game/DataAssets/Character") }).LockedType, FName(TEXT("Character")));
	TestFalse(TEXT("Frozen SubZone authoring is not re-enabled"),
		FRPGDataAssetWizard::ResolveContext({ TEXT("/Game/DataAssets/SubZone") }).Error.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGWizardValidationTest, "IronicRPG.RPGId.Wizard.RejectsInvalidPlans",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRPGWizardValidationTest::RunTest(const FString& Parameters)
{
	auto Input = RPGWizardTests::Request();
	FRPGWizardPlan Plan;
	FText Error;
	for (const FString& Name : { FString(), FString(TEXT("DA_")), FString(TEXT("../Escape")), FString(TEXT("Sub/Name")), FString(TEXT("Bad.Name")) })
	{
		Input.AssetName = Name;
		TestFalse(TEXT("Invalid names are rejected before creation"), FRPGDataAssetWizard::BuildPlan(Input, Plan, Error));
		TestFalse(TEXT("The author sees a reason"), Error.IsEmpty());
	}
	Input.AssetName = TEXT("DA_ValidName");
	Input.Id = FRPGId(TEXT("i00+1"));
	TestFalse(TEXT("Only decimal RPGId digits are accepted"), FRPGDataAssetWizard::BuildPlan(Input, Plan, Error));
	Input.Id = FRPGId(TEXT("c0000"));
	TestFalse(TEXT("An Id from another type is rejected"), FRPGDataAssetWizard::BuildPlan(Input, Plan, Error));
	Input.AssetType = TEXT("Zone");
	Input.Id = FRPGId(TEXT("z3000"));
	TestFalse(TEXT("Zone Ids cannot bypass Level binding"), FRPGDataAssetWizard::BuildPlan(Input, Plan, Error));
	Input.Id = {};
	TestTrue(TEXT("A Zone draft may be created for subsequent Level binding"), FRPGDataAssetWizard::BuildPlan(Input, Plan, Error));
	TestEqual(TEXT("A Zone draft also routes to its canonical folder"), Plan.Folder, FString(TEXT("/Game/DataAssets/Zone")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGWizardCreationTest, "IronicRPG.RPGId.Wizard.CreateClaimCollisionAndSave",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRPGWizardCreationTest::RunTest(const FString& Parameters)
{
	using namespace RPGWizardTests;
	FCreatedAssets Cleanup;
	auto Input = Request();
	Input.DisplayName = FText::FromString(TEXT("Wizard display name"));
	auto First = FRPGDataAssetWizard::Create(Input, false);
	if (!TestNotNull(TEXT("The real AssetTools factory creates an Item"), First.Asset)) { AddError(First.Error.ToString()); return false; }
	Cleanup.Assets.Add(First.Asset);
	TestTrue(TEXT("The created class matches AssetType"), First.Asset->IsA<UItemAsset>());
	TestEqual(TEXT("Assets invoked from UI folders are placed in the Item folder"),
		FPackageName::GetLongPackagePath(First.Asset->GetOutermost()->GetName()), FString(TEXT("/Game/DataAssets/Item")));
	TestEqual(TEXT("The display name is written rather than changing a getter copy"),
		First.Asset->GetDisplayName().ToString(), Input.DisplayName.ToString());
	TestFalse(TEXT("An optional empty Id remains unclaimed"), First.Asset->GetId().IsValid());
	const auto Duplicate = FRPGDataAssetWizard::Create(Input, false);
	TestNull(TEXT("A duplicate destination does not overwrite the asset"), Duplicate.Asset);
	TestFalse(TEXT("Name collision has an author-facing message"), Duplicate.Error.IsEmpty());
	const auto Suggested = Suggest(First.Asset);
	if (!TestTrue(TEXT("The common Claim service supplies a free Id"), Suggested.SuggestedId.IsValid()))
	{
		AddError(Suggested.Message.ToString());
		return false;
	}
	auto ClaimedInput = Request();
	ClaimedInput.Id = Suggested.SuggestedId;
	auto Claimed = FRPGDataAssetWizard::Create(ClaimedInput, false);
	if (!TestNotNull(TEXT("Creation uses the common Claim writer"), Claimed.Asset)) { AddError(Claimed.Error.ToString()); return false; }
	Cleanup.Assets.Add(Claimed.Asset);
	TestEqual(TEXT("The new asset owns the requested RPGId"), Claimed.Asset->GetId(), ClaimedInput.Id);
	TestEqual(TEXT("AssetManager resolves the new Claim"),
		URPGAssetManager::Get().GetPrimaryAssetPath(ClaimedInput.Id.ToPrimaryAssetId()), FSoftObjectPath(Claimed.Asset));
	auto CollisionInput = Request();
	CollisionInput.Id = ClaimedInput.Id;
	const auto Collision = FRPGDataAssetWizard::Create(CollisionInput, false);
	TestNull(TEXT("An occupied RPGId is rejected"), Collision.Asset);
	TestFalse(TEXT("Claim rejection is visible to the author"), Collision.Error.IsEmpty());
	FRPGWizardPlan Plan;
	FText Error;
	FRPGDataAssetWizard::BuildPlan(CollisionInput, Plan, Error);
	const FSoftObjectPath RejectedPath(Plan.Folder / Plan.Name + TEXT(".") + Plan.Name);
	auto& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	TestFalse(TEXT("A rejected creation leaves no asset registry row"), Registry.GetAssetByObjectPath(RejectedPath).IsValid());
	TestNull(TEXT("A rejected creation leaves no public object at the destination"), FindObject<UObject>(nullptr, *RejectedPath.ToString()));
	TestEqual(TEXT("The first owner's mapping is preserved"),
		URPGAssetManager::Get().GetPrimaryAssetPath(ClaimedInput.Id.ToPrimaryAssetId()), FSoftObjectPath(Claimed.Asset));
	auto SavedInput = Request();
	SavedInput.Id = Suggest(First.Asset).SuggestedId;
	const auto Saved = FRPGDataAssetWizard::Create(SavedInput, true);
	if (!TestNotNull(TEXT("A valid asset is created for saving"), Saved.Asset)) { AddError(Saved.Error.ToString()); return false; }
	Cleanup.Assets.Add(Saved.Asset);
	TestTrue(TEXT("The wizard saves the new package"), Saved.bSaved);
	TestTrue(TEXT("The asset exists on disk in the canonical folder"), FPackageName::DoesPackageExist(Saved.Asset->GetOutermost()->GetName()));
	TestFalse(TEXT("A successful save leaves a clean package"), Saved.Asset->GetOutermost()->IsDirty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGWizardPresentationTest, "IronicRPG.RPGId.Wizard.WidgetAndMenu",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRPGWizardPresentationTest::RunTest(const FString& Parameters)
{
	const auto Locked = SNew(SRPGDataAssetWizard).SourcePaths(TArray<FString>{ TEXT("/Game/DataAssets/Character/Enemies") });
	const auto Free = SNew(SRPGDataAssetWizard).SourcePaths(TArray<FString>{ TEXT("/Game/UI") });
	const auto LockedCombo = RPGWizardTests::FindCombo(Locked);
	const auto FreeCombo = RPGWizardTests::FindCombo(Free);
	if (!TestTrue(TEXT("Both real wizard widgets have an AssetType selector"), LockedCombo && FreeCombo)) { return false; }
	TestFalse(TEXT("The folder-constrained selector is disabled"), LockedCombo->IsEnabled());
	TestTrue(TEXT("The generic selector remains enabled"), FreeCombo->IsEnabled());
	const auto* Entry = UToolMenus::Get()->FindMenu(TEXT("ContentBrowser.AddNewContextMenu"));
	TestNotNull(TEXT("The native Content Browser Add menu is available"), Entry);
	auto* Context = NewObject<UContentBrowserDataMenuContext_AddNewMenu>();
	Context->SelectedPaths.Add(TEXT("/All/Game/DataAssets/Character"));
	Context->bContainsValidPackagePath = true;
	const FToolMenuContext MenuContext(Context);
	UToolMenu* Menu = UToolMenus::Get()->GenerateMenu(TEXT("ContentBrowser.AddNewContextMenu"), MenuContext);
	const auto* Section = Menu ? Menu->FindSection(TEXT("RPGDataAssets")) : nullptr;
	TestNotNull(TEXT("The real Add menu offers the wizard entry"), Section ? Section->FindEntry(TEXT("RPGDataAssetWizard")) : nullptr);
	return true;
}
#endif
