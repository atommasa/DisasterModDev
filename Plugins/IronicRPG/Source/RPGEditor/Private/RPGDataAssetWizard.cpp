// Copyright Ironic Studio. All Rights Reserved.
#include "RPGDataAssetWizard.h"

#include "AssetRegistry/AssetRegistryModule.h"
#include "AssetToolsModule.h"
#include "Assets/RPGAssetManager.h"
#include "Assets/RPGPrimaryAsset.h"
#include "ContentBrowserDataSubsystem.h"
#include "Editor.h"
#include "Factories/DataAssetFactory.h"
#include "FileHelpers.h"
#include "IContentBrowserDataModule.h"
#include "IAssetTools.h"
#include "Levels/GameZoneAsset.h"
#include "Misc/PackageName.h"
#include "RPGIdClaimAdapter.h"
#include "RPGIdClaimEditor.h"
#include "RPGSettings.h"
#include "ScopedTransaction.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

#define LOCTEXT_NAMESPACE "RPGDataAssetWizard"

TArray<FRPGWizardAssetType> FRPGDataAssetWizard::GetTypes()
{
	TArray<FRPGWizardAssetType> Types;
	const auto* Manager = GEngine ? Cast<URPGAssetManager>(GEngine->AssetManager) : nullptr;
	if (!Manager) { return Types; }
	TArray<UClass*> Classes;
	GetDerivedClasses(URPGPrimaryAsset::StaticClass(), Classes, true);
	for (UClass* Class : Classes)
	{
		if (Class->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated | CLASS_NewerVersionExists | CLASS_CompiledFromBlueprint)) { continue; }
		const auto* CDO = Class->GetDefaultObject<URPGPrimaryAsset>();
		const FName Type = CDO->GetAssetType();
		FPrimaryAssetTypeInfo Info;
		if (Type.IsNone() || Manager->GetAssetTypeClass(Type) != Class || !Manager->GetPrimaryAssetTypeInfo(Type, Info)
			|| Info.bHasBlueprintClasses || Info.AssetBaseClassLoaded != Class) { continue; }
		const bool bCanCreate = RPGIdClaimPrivate::FindAdapter(Class) && Manager->GetIdPrefix(Type) == CDO->GetAssetIdPrefix();
		Types.Add({ Type, Class, bCanCreate, bCanCreate && Class != UGameZoneAsset::StaticClass() });
	}
	Types.Sort([](const FRPGWizardAssetType& A, const FRPGWizardAssetType& B) { return A.Type.LexicalLess(B.Type); });
	return Types;
}

FRPGWizardContext FRPGDataAssetWizard::ResolveContext(const TArray<FString>& Paths)
{
	FRPGWizardContext Result;
	const auto Types = GetTypes();
	const auto* Data = IContentBrowserDataModule::Get().GetSubsystem();
	for (const FString& Path : Paths)
	{
		FString InternalPath = Path;
		FString ConvertedPath;
		if (Data && Data->TryConvertVirtualPath(Path, ConvertedPath) == EContentBrowserPathType::Internal) { InternalPath = ConvertedPath; }
		InternalPath.RemoveFromEnd(TEXT("/"));
		const FString Root(TEXT("/Game/DataAssets/"));
		if (!InternalPath.StartsWith(Root, ESearchCase::IgnoreCase)) { continue; }
		TArray<FString> Parts;
		InternalPath.RightChop(Root.Len()).ParseIntoArray(Parts, TEXT("/"), true);
		if (Parts.Contains(TEXT("..")) || Parts.Contains(TEXT(".")))
		{
			Result.Error = LOCTEXT("BadPath", "Select a valid Content Browser folder.");
			return Result;
		}
		const FName FolderType(Parts.IsEmpty() ? NAME_None : FName(*Parts[0]));
		const auto* Match = Types.FindByPredicate([FolderType](const auto& Type) { return Type.Type == FolderType; });
		if (!Match) { continue; }
		if (!Result.LockedType.IsNone() && Result.LockedType != Match->Type)
		{
			Result.Error = LOCTEXT("MixedTypes", "Select folders belonging to a single AssetType before opening the wizard.");
			return Result;
		}
		Result.LockedType = Match->Type;
		if (!Match->bCanCreate)
		{
			Result.Error = LOCTEXT("Frozen", "This AssetType has no supported creation workflow. Legacy SubZone authoring remains disabled.");
			return Result;
		}
	}
	for (const auto& Type : Types)
	{
		if (Type.bCanCreate && (Result.LockedType.IsNone() || Result.LockedType == Type.Type)) { Result.AvailableTypes.Add(Type); }
	}
	if (Result.AvailableTypes.IsEmpty()) { Result.Error = LOCTEXT("NoTypes", "No registered RPG AssetTypes are available for creation."); }
	return Result;
}

bool FRPGDataAssetWizard::BuildPlan(const FRPGWizardRequest& Request, FRPGWizardPlan& OutPlan, FText& OutError)
{
	OutPlan = {};
	OutError = FText();
	const auto Context = ResolveContext(Request.SourcePaths);
	if (!Context.Error.IsEmpty()) { OutError = Context.Error; return false; }
	const auto* Type = Context.AvailableTypes.FindByPredicate([&Request](const auto& Entry) { return Entry.Type == Request.AssetType; });
	if (!Type)
	{
		OutError = LOCTEXT("RestrictedType", "Choose an allowed AssetType. The current folder may restrict which type can be created.");
		return false;
	}
	FString Name = Request.AssetName.TrimStartAndEnd();
	if (!Name.RemoveFromStart(TEXT("DA_"), ESearchCase::IgnoreCase)) { Name.RemoveFromStart(TEXT("PDA_"), ESearchCase::IgnoreCase); }
	if (Name.IsEmpty()) { OutError = LOCTEXT("EmptyName", "Enter an asset name."); return false; }
	if (!FName::IsValidXName(Name, INVALID_OBJECTNAME_CHARACTERS, &OutError)) { return false; }
	OutPlan.Folder = TEXT("/Game/DataAssets/") + Type->Type.ToString();
	OutPlan.Name = TEXT("DA_") + Name;
	OutPlan.Class = Type->Class;
	const FString ObjectPath = OutPlan.Folder / OutPlan.Name + TEXT(".") + OutPlan.Name;
	if (Name.Contains(TEXT("/")) || Name.Contains(TEXT("\\")))
	{
		OutError = LOCTEXT("NameOnly", "Enter a name without a folder path.");
		return false;
	}
	if (!FPackageName::IsValidObjectPath(ObjectPath, &OutError)) { return false; }
	if (Request.Id.IsValid())
	{
		if (!Type->bCanClaimOnCreate)
		{
			OutError = LOCTEXT("ZoneId", "Create the Zone without an Id, then configure its Level binding and claim the Id in Details.");
			return false;
		}
		const auto* CDO = Type->Class->GetDefaultObject<URPGPrimaryAsset>();
		const FString Prefix = CDO->GetAssetIdPrefix().ToString();
		const FString Id = Request.Id.ToString();
		const int32 Digits = GetDefault<URPGSettings>()->NumericLen;
		if (Digits < 1 || Digits > 9)
		{
			OutError = LOCTEXT("InvalidFormat", "The configured RPGId numeric length must be between 1 and 9.");
			return false;
		}
		bool bOnlyDigits = true;
		for (const TCHAR Character : Id.Right(Digits)) { bOnlyDigits &= Character >= TEXT('0') && Character <= TEXT('9'); }
		if (Id.Len() != Prefix.Len() + Digits || !Id.StartsWith(Prefix, ESearchCase::IgnoreCase)
			|| !bOnlyDigits || Request.Id.GetRebuiltIdType() != Type->Type)
		{
			OutError = LOCTEXT("InvalidId", "Enter a valid RPGId for the selected AssetType, or leave it empty to claim it later in Details.");
			return false;
		}
	}
	return true;
}

FRPGWizardResult FRPGDataAssetWizard::Create(const FRPGWizardRequest& Request, bool bSave)
{
	FRPGWizardResult Result;
	FRPGWizardPlan Plan;
	if (!IsInGameThread() || !GEditor || GEditor->PlayWorld || GIsPlayInEditorWorld || IsRunningCookCommandlet())
	{
		Result.Error = LOCTEXT("Environment", "RPG assets cannot be created during play or cook.");
		return Result;
	}
	if (!BuildPlan(Request, Plan, Result.Error)) { return Result; }
	const FString PackageName = Plan.Folder / Plan.Name;
	const FSoftObjectPath ObjectPath(PackageName + TEXT(".") + Plan.Name);
	FAssetToolsModule& Tools = FModuleManager::LoadModuleChecked<FAssetToolsModule>(TEXT("AssetTools"));
	IAssetRegistry& Registry = FModuleManager::LoadModuleChecked<FAssetRegistryModule>(TEXT("AssetRegistry")).Get();
	if (FPackageName::DoesPackageExist(PackageName) || FindObject<UObject>(nullptr, *ObjectPath.ToString())
		|| Registry.GetAssetByObjectPath(ObjectPath).IsValid())
	{
		Result.Error = LOCTEXT("NameCollision", "An asset already exists at the destination. Choose another name.");
		return Result;
	}
	if (!Tools.Get().AllPassWritableFolderFilter({ Plan.Folder }))
	{
		Result.Error = LOCTEXT("ReadOnly", "The destination folder is not writable.");
		return Result;
	}
	FScopedTransaction Transaction(LOCTEXT("CreateTransaction", "Create RPG Data Asset"));
	TStrongObjectPtr<UDataAssetFactory> Factory(NewObject<UDataAssetFactory>());
	Factory->DataAssetClass = Plan.Class.Get();
	auto* Asset = Cast<URPGPrimaryAsset>(Tools.Get().CreateAsset(Plan.Name, Plan.Folder, Plan.Class.Get(), Factory.Get()));
	if (!Asset) { Transaction.Cancel(); Result.Error = LOCTEXT("CreateFailed", "The asset could not be created."); return Result; }
	if (Request.Id.IsValid())
	{
		const FRPGIdClaimResult Claim = FRPGIdClaimEditor::Execute({ { Asset }, {}, Request.Id });
		if (!Claim.CanApply())
		{
			// Discard only this new, unsaved object; no existing asset or package is deleted.
			FAssetRegistryModule::AssetDeleted(Asset);
			UPackage* Package = Asset->GetOutermost();
			Asset->ClearFlags(RF_Public | RF_Standalone);
			Asset->SetFlags(RF_Transient);
			Asset->Rename(nullptr, GetTransientPackage(), REN_DontCreateRedirectors | REN_NonTransactional);
			Package->SetDirtyFlag(false);
			Transaction.Cancel();
			Result.Error = Claim.Message;
			return Result;
		}
	}
	Asset->Modify();
	FText DisplayName = Request.DisplayName;
	if (DisplayName.IsEmpty()) { DisplayName = FText::FromString(Plan.Name.RightChop(3)); }
	FindFProperty<FTextProperty>(URPGPrimaryAsset::StaticClass(), TEXT("DisplayName"))->SetPropertyValue_InContainer(Asset, DisplayName);
	Asset->MarkPackageDirty();
	Result.Asset = Asset;
	if (bSave)
	{
		Result.bSaved = UEditorLoadingAndSavingUtils::SavePackages({ Asset->GetOutermost() }, true);
		if (!Result.bSaved) { Result.Error = LOCTEXT("SaveFailed", "The asset was created but could not be saved. Save it from its asset editor."); }
	}
	return Result;
}

#undef LOCTEXT_NAMESPACE
