// Copyright Epic Games, Inc. All Rights Reserved.


#include "RPGEditor.h"
#include "AssetToolsModule.h"
#include "IPropertyChangeListener.h"
#include "PropertyEditorModule.h"
#include "RPGIdPropCustomization.h"
#include "RPGIdBlueprintAssetType.h"
#include "CharacterSaveDataCustomization.h"
#include "CharacterAppearanceCustomization.h"
#include "CharacterStateTreeReferenceCustomization.h"
#include "StateTreeSlotEditorExtension.h"
#include "CharacterStateTreeSlotCustomization.h"
#include "GameZoneEntryIdCustomization.h"
#include "GameZoneMapLayerIdCustomization.h"
#include "GameZoneMapSheetIdCustomization.h"
#include "Assets/CharacterAssetCustomization.h"
#include "GameZoneBakeCoordinator.h"
#include "GameZoneBindingCoordinator.h"
#include "GameZonePIEAuthorizer.h"
#include "RPGReleaseSealService.h"
#include "RPGIdManagerUI.h"
#include "RPGIdPendingReservationCoordinator.h"
#include "RPGIdReferenceMigrationHandoff.h"
#include "RPGIdMigrationSave.h"
#include "RPGIdBlueprintReferenceIndex.h"
#include "RPGIdBlueprintSearchExtension.h"
#include "RPGIdCategoryUI.h"
#include "RPGContentBrowserSort.h"
#include "RPGDataAssetWizard.h"
#include "MaterialParameterOverridesCustomization.h"
#include "LootItemCustomization.h"

#define LOCTEXT_NAMESPACE "FRPGEditorModule"

void FRPGEditorModule::StartupModule()
{
	UStateTreeSlotEditorExtension::Register();
	if (!GIsEditor) { return; }

	FGameZoneBindingCoordinator::Register();
	FGameZoneBakeCoordinator::Register();
	FGameZonePIEAuthorizer::Register();
	FRPGReleaseSealService::Register();
	FRPGIdPendingReservationCoordinator::Register();
	FRPGIdReferenceMigrationHandoff::Register();
	FRPGIdMigrationSave::Register();
	FRPGIdBlueprintReferenceIndex::Register();
	URPGIdBlueprintSearchExtension::Register();
	FRPGIdCategoryUI::Register();
	FRPGContentBrowserSort::Register();
	FRPGDataAssetWizard::Register();
	FRPGIdManagerUI::Register();
	RPGIdBlueprintAssetType::Register();

	FRPGEditorStyleSet& RPGEditorStyleSet = FRPGEditorStyleSet::Get();

	FPropertyEditorModule& PropertyModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");
	EquipmentAuthoring::Register();
	PropertyModule.RegisterCustomPropertyTypeLayout("LootData",
		FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FLootItemCustomization::MakeInstance));
	PropertyModule.RegisterCustomPropertyTypeLayout("MaterialParameterOverrides",
		FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FMaterialParameterOverridesCustomization::MakeInstance));
	for (const FName Type : { FName("CharacterAppearanceMaterial"), FName("CharacterAppearancePart"), FName("CharacterAppearanceAttachment") })
	{
		PropertyModule.RegisterCustomPropertyTypeLayout(Type,
			FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FCharacterAppearanceStructCustomization::MakeInstance));
	}
	PropertyModule.RegisterCustomPropertyTypeLayout("CharacterStateTreeConfig",
		FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FCharacterStateTreeConfigCustomization::MakeInstance));
	PropertyModule.RegisterCustomPropertyTypeLayout("RPGLinkedStateTreeOverride",
		FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FCharacterStateTreeSlotCustomization::MakeInstance));
	PropertyModule.RegisterCustomPropertyTypeLayout("RPGStateTreeReference",
		FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FCharacterStateTreeReferenceCustomization::MakeInstance));

	PropertyModule.RegisterCustomPropertyTypeLayout(
		"RPGId",
		FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FRPGIdCustomization::MakeInstance));
	PropertyModule.RegisterCustomPropertyTypeLayout(
		"CharacterSaveData",
		FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FCharacterSaveDataCustomization::MakeInstance));
	PropertyModule.RegisterCustomPropertyTypeLayout(
		"GameZoneEntryId",
		FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FGameZoneEntryIdCustomization::MakeInstance));
	PropertyModule.RegisterCustomPropertyTypeLayout(
		"GameZoneMapLayerId",
		FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FGameZoneMapLayerIdCustomization::MakeInstance));
	PropertyModule.RegisterCustomPropertyTypeLayout(
		"GameZoneMapSheetId",
		FOnGetPropertyTypeCustomizationInstance::CreateStatic(&FGameZoneMapSheetIdCustomization::MakeInstance));

	TArray<UClass*> Classes;
	GetDerivedClasses(URPGPrimaryAsset::StaticClass(), Classes, true);

	Classes.Add(URPGPrimaryAsset::StaticClass());

	for (UClass* Class : Classes)
	{
		if (!Class)
		{
			continue;
		}

		if (Class == UCharacterAsset::StaticClass())
		{
			PropertyModule.RegisterCustomClassLayout(
				"CharacterAsset",
				FOnGetDetailCustomizationInstance::CreateStatic(&FCharacterAssetCustomization::MakeInstance));

			continue;
		}
		if (Class == UCharacterAppearanceAsset::StaticClass())
		{
			PropertyModule.RegisterCustomClassLayout(Class->GetFName(),
				FOnGetDetailCustomizationInstance::CreateStatic(&FCharacterAppearanceCustomization::MakeInstance));
			continue;
		}

		PropertyModule.RegisterCustomClassLayout(
			Class->GetFName(),
			FOnGetDetailCustomizationInstance::CreateStatic(&FRPGPrimaryAssetCustomization<URPGPrimaryAsset>::MakeInstance)
		);
	}

	RPGIdPinFactory = MakeShared<FRPGIdGraphPinFactory>();
	FEdGraphUtilities::RegisterVisualPinFactory(RPGIdPinFactory);
}

void FRPGEditorModule::ShutdownModule()
{
	UStateTreeSlotEditorExtension::Unregister();
	if (!GIsEditor) { return; }

	FRPGIdManagerUI::Unregister();
	RPGIdBlueprintAssetType::Unregister();
	FRPGDataAssetWizard::Unregister();
	FRPGContentBrowserSort::Unregister();
	FRPGIdCategoryUI::Unregister();
	URPGIdBlueprintSearchExtension::Unregister();
	FRPGIdBlueprintReferenceIndex::Unregister();
	FRPGIdMigrationSave::Unregister();
	FRPGIdReferenceMigrationHandoff::Unregister();
	FRPGIdPendingReservationCoordinator::Unregister();
	FRPGReleaseSealService::Unregister();
	FGameZonePIEAuthorizer::Unregister();
	FGameZoneBakeCoordinator::Unregister();
	FGameZoneBindingCoordinator::Unregister();

	FPropertyEditorModule& PropertyModule = FModuleManager::LoadModuleChecked<FPropertyEditorModule>("PropertyEditor");

	EquipmentAuthoring::Unregister();
	PropertyModule.UnregisterCustomPropertyTypeLayout("LootData");
	PropertyModule.UnregisterCustomPropertyTypeLayout("MaterialParameterOverrides");
	PropertyModule.UnregisterCustomClassLayout("CharacterAsset");
	PropertyModule.UnregisterCustomClassLayout("CharacterAppearanceAsset");
	PropertyModule.UnregisterCustomPropertyTypeLayout("CharacterAppearanceMaterial");
	PropertyModule.UnregisterCustomPropertyTypeLayout("CharacterAppearancePart");
	PropertyModule.UnregisterCustomPropertyTypeLayout("CharacterAppearanceAttachment");
	PropertyModule.UnregisterCustomPropertyTypeLayout("RPGStateTreeReference");
	PropertyModule.UnregisterCustomPropertyTypeLayout("CharacterStateTreeConfig");
	PropertyModule.UnregisterCustomPropertyTypeLayout("RPGLinkedStateTreeOverride");
	PropertyModule.UnregisterCustomPropertyTypeLayout("GameZoneMapLayerId");
	PropertyModule.UnregisterCustomPropertyTypeLayout("GameZoneMapSheetId");

	if (RPGIdPinFactory.IsValid())
	{
		FEdGraphUtilities::UnregisterVisualPinFactory(RPGIdPinFactory);
		RPGIdPinFactory.Reset();
	}
}

#undef LOCTEXT_NAMESPACE

IMPLEMENT_MODULE(FRPGEditorModule, RPGEditor)
