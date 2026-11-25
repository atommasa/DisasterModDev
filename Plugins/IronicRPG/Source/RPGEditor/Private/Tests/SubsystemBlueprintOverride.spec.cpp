// Copyright Ironic Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Engine/AssetManagerSettings.h"
#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Settings/SaveSystemSettings.h"
#include "Subsystems/SubsystemBlueprintLibrary.h"
#include "Subsystems/WorldSubsystem.h"
#include "Templates/UnrealTemplate.h"
#include "UObject/Package.h"
#include "UObject/StrongObjectPtr.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSubsystemBlueprintOverrideTest, "IronicRPG.RPGEditor.SubsystemBlueprintOverride",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FSubsystemBlueprintOverrideTest::RunTest(const FString&)
{
	UClass* InventoryClass = LoadClass<UGameInstanceSubsystem>(nullptr, TEXT("/Script/ItemSystem.InventorySubsystem"));
	UClass* CombatClass = LoadClass<UWorldSubsystem>(nullptr, TEXT("/Script/CombatSystem.CombatSubsystem"));
	if (!TestTrue(TEXT("The native inventory and combat classes exist"), InventoryClass && CombatClass)) { return false; }

	const FString TestId = FGuid::NewGuid().ToString(EGuidFormats::Digits);
	UPackage* Package = CreatePackage(*(TEXT("/Temp/InventoryOverride_") + TestId));
	auto CreateImplementation = [Package](UClass* Class, FName Name)
	{
		return FKismetEditorUtilities::CreateBlueprint(Class, Package, Name, BPTYPE_Normal,
			UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
	};
	UBlueprint* OtherInventory = CreateImplementation(InventoryClass, TEXT("BP_InventoryA"));
	UBlueprint* SelectedInventory = CreateImplementation(InventoryClass, TEXT("BP_InventoryB"));
	UBlueprint* SelectedCombat = CreateImplementation(CombatClass, TEXT("BP_Combat"));
	const TArray<UBlueprint*> Implementations = { OtherInventory, SelectedInventory, SelectedCombat };
	ON_SCOPE_EXIT
	{
		for (UBlueprint* Blueprint : Implementations)
		{
			if (Blueprint && Blueprint->GeneratedClass) { Blueprint->GeneratedClass->SetFlags(RF_Transient); }
		}
		Package->SetDirtyFlag(false);
	};
	for (const UBlueprint* Blueprint : Implementations)
	{
		if (!TestTrue(TEXT("The implementation Blueprint compiles"), Blueprint && Blueprint->GeneratedClass)) { return false; }
	}

	auto& AssetTypes = GetMutableDefault<UAssetManagerSettings>()->PrimaryAssetTypesToScan;
	TGuardValue<TArray<FPrimaryAssetTypeInfo>> RestoreAssetTypes(AssetTypes, AssetTypes);
	AssetTypes.Emplace(FName(TEXT("InventoryTest")), SelectedInventory->GeneratedClass, true, false);
	auto* SaveSettings = GetMutableDefault<USaveSystemSettings>();
	TGuardValue<FString> RestorePrefix(SaveSettings->SaveSlotPrefix, TEXT("InventoryOverrideTest.") + TestId + TEXT("."));

	TStrongObjectPtr<UGameInstance> Game(NewObject<UGameInstance>(GEngine));
	Game->InitializeStandalone();
	UWorld* World = Game->GetWorld();
	ON_SCOPE_EXIT
	{
		Game->Shutdown();
		if (World) { World->DestroyWorld(false); GEngine->DestroyWorldContext(World); }
		UGameplayStatics::DeleteGameInSlot(SaveSettings->SaveSlotPrefix + SaveSettings->MetaDataSaveSlotName, 0);
	};
	const auto* SelectedInventoryInstance = USubsystemBlueprintLibrary::GetGameInstanceSubsystem(World, SelectedInventory->GeneratedClass.Get());
	TestNotNull(TEXT("The Blueprint getter resolves the selected inventory"), SelectedInventoryInstance);
	TestTrue(TEXT("Both Blueprint getters resolve the same inventory instance"),
		SelectedInventoryInstance == USubsystemBlueprintLibrary::GetGameInstanceSubsystem(World, InventoryClass));
	TestTrue(TEXT("C++ lookup resolves the same inventory instance"), Game->GetSubsystemBase(InventoryClass) == SelectedInventoryInstance);
	TestNull(TEXT("The other inventory Blueprint has no instance"), Game->GetSubsystemBase(OtherInventory->GeneratedClass.Get()));

	const auto* SelectedCombatInstance = USubsystemBlueprintLibrary::GetWorldSubsystem(World, SelectedCombat->GeneratedClass.Get());
	TestNotNull(TEXT("The Blueprint getter resolves the selected combat subsystem"), SelectedCombatInstance);
	TestTrue(TEXT("Both Blueprint getters resolve the same combat instance"),
		SelectedCombatInstance == USubsystemBlueprintLibrary::GetWorldSubsystem(World, CombatClass));
	TestTrue(TEXT("C++ lookup resolves the same combat instance"), World->GetSubsystemBase(CombatClass) == SelectedCombatInstance);
	return true;
}

#endif
