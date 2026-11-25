// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "DataTypes/RPGId.h"

class URPGPrimaryAsset;

struct FRPGWizardAssetType
{
	FName Type;
	TWeakObjectPtr<UClass> Class;
	bool bCanCreate = false;
	bool bCanClaimOnCreate = false;
};

struct FRPGWizardContext
{
	TArray<FRPGWizardAssetType> AvailableTypes;
	FName LockedType;
	FText Error;
};

struct FRPGWizardRequest
{
	TArray<FString> SourcePaths;
	FName AssetType;
	FString AssetName;
	FText DisplayName;
	FRPGId Id;
};

struct FRPGWizardPlan
{
	TWeakObjectPtr<UClass> Class;
	FString Folder;
	FString Name;
};

struct FRPGWizardResult
{
	URPGPrimaryAsset* Asset = nullptr;
	bool bSaved = false;
	FText Error;
};

class FRPGDataAssetWizard
{
public:
	static TArray<FRPGWizardAssetType> GetTypes();
	static FRPGWizardContext ResolveContext(const TArray<FString>& Paths);
	static bool BuildPlan(const FRPGWizardRequest& Request, FRPGWizardPlan& OutPlan, FText& OutError);
	static FRPGWizardResult Create(const FRPGWizardRequest& Request, bool bSave);
	static void Register();
	static void Unregister();
	static void Open(const TArray<FString>& SourcePaths);
};
