// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Assets/RPGAssetLibrary.h"
#include "Engine/Blueprint.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Components/ActorComponent.h"
#include "Items/ItemAsset.h"
#include "Kismet/GameplayStatics.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "ScalableFloat.h"
#include "Settings/SaveSystemSettings.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQuickCombatSlotRefreshTest, "IronicRPG.RPGEditor.QuickCombatSlotRefresh",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FQuickCombatSlotRefreshTest::RunTest(const FString&)
{
	const auto* Blueprint = LoadObject<UBlueprint>(nullptr,
		TEXT("/Game/Items/QuickCombatItem/BP_QuickCombatItemComponent.BP_QuickCombatItemComponent"));
	const FRPGId ItemId(TEXT("i0001"));
	auto* Item = Cast<UItemAsset>(URPGAssetLibrary::LoadAssetByRPGId(ItemId));
	if (!TestTrue(TEXT("The current Blueprint and item exist"), Blueprint && Blueprint->GeneratedClass && Item)) { return false; }
	auto* FragmentClass = LoadClass<UItemFragment>(nullptr, TEXT("/Game/Items/Fragments/BP_QuickCombatItem.BP_QuickCombatItem_C"));
	auto* Fragment = FragmentClass ? Item->FindFragmentByClass(FragmentClass) : nullptr;
	const auto* LimitProperty = Fragment ? FindFProperty<FStructProperty>(Fragment->GetClass(), TEXT("LimitUses")) : nullptr;
	if (!TestNotNull(TEXT("The reported item has the quick combat fragment"), LimitProperty)) { return false; }
	auto& Limit = *LimitProperty->ContainerPtrToValuePtr<FScalableFloat>(Fragment);
	TGuardValue<FScalableFloat> RestoreLimit(Limit, FScalableFloat(3.0f));

	auto* SaveSettings = GetMutableDefault<USaveSystemSettings>();
	TGuardValue<FString> RestorePrefix(SaveSettings->SaveSlotPrefix, FString(TEXT("QuickCombatRefreshFixture.")) + FGuid::NewGuid().ToString() + TEXT("."));
	UGameInstance* Game = NewObject<UGameInstance>(GEngine);
	Game->InitializeStandalone();
	UWorld* World = Game->GetWorld();
	ON_SCOPE_EXIT
	{
		Game->Shutdown();
		if (World) { World->DestroyWorld(false); GEngine->DestroyWorldContext(World); }
		UGameplayStatics::DeleteGameInSlot(SaveSettings->SaveSlotPrefix + SaveSettings->MetaDataSaveSlotName, 0);
	};
	AActor* Owner = World->SpawnActor<AActor>();
	auto* Component = NewObject<UActorComponent>(Owner, Blueprint->GeneratedClass.Get());
	Component->RegisterComponent();

	UFunction* Resize = Component->FindFunction(TEXT("ResizeSlots"));
	UFunction* Refresh = Component->FindFunction(TEXT("RefreshItemUses"));
	UFunction* Equip = Component->FindFunction(TEXT("EquipItemSlot"));
	if (!TestTrue(TEXT("The production Blueprint entry points are present"), Resize && Refresh && Equip)) { return false; }
	Component->ProcessEvent(Resize, nullptr);
	FStructOnScope EmptyRefresh(Refresh);
	Component->ProcessEvent(Refresh, EmptyRefresh.GetStructMemory());

	FStructOnScope EquipParams(Equip);
	const auto* EquipId = FindFProperty<FStructProperty>(Equip, TEXT("ItemId"));
	if (!TestNotNull(TEXT("EquipItemSlot accepts an ID"), EquipId)) { return false; }
	*EquipId->ContainerPtrToValuePtr<FRPGId>(EquipParams.GetStructMemory()) = ItemId;
	Component->ProcessEvent(Equip, EquipParams.GetStructMemory());

	FStructOnScope ValidRefresh(Refresh);
	const auto* RefreshId = FindFProperty<FStructProperty>(Refresh, TEXT("ItemId"));
	if (!TestNotNull(TEXT("The refresh accepts an ID"), RefreshId)) { return false; }
	*RefreshId->ContainerPtrToValuePtr<FRPGId>(ValidRefresh.GetStructMemory()) = ItemId;
	for (int32 Call = 0; Call < 8; ++Call)
	{
		Component->ProcessEvent(Refresh, EmptyRefresh.GetStructMemory());
		Component->ProcessEvent(Refresh, ValidRefresh.GetStructMemory());
	}
	TestEqual(TEXT("Empty and warm slot refreshes start no latent actions"), World->GetLatentActionManager().GetNumActionsForObject(Component), 0);
	const FStructProperty* SaveData = nullptr;
	for (TFieldIterator<FStructProperty> It(Component->GetClass()); It; ++It)
	{
		if (It->Struct->GetName() == TEXT("S_QuickCombatItemSaveData")) { SaveData = *It; break; }
	}
	if (!TestNotNull(TEXT("The component has shortcut save data"), SaveData)) { return false; }
	for (TFieldIterator<FArrayProperty> It(SaveData->Struct); It; ++It)
	{
		if (!It->GetName().StartsWith(TEXT("Items_"))) { continue; }
		FScriptArrayHelper Slots(*It, It->ContainerPtrToValuePtr<void>(SaveData->ContainerPtrToValuePtr<void>(Component)));
		if (!TestTrue(TEXT("Slot zero is available"), Slots.IsValidIndex(0))) { return false; }
		const UScriptStruct* SlotStruct = CastFieldChecked<FStructProperty>(It->Inner)->Struct;
		const FStructProperty* SlotItemId = nullptr;
		for (TFieldIterator<FStructProperty> Field(SlotStruct); Field; ++Field)
		{
			if (Field->Struct == FRPGId::StaticStruct()) { SlotItemId = *Field; break; }
		}
		if (!TestNotNull(TEXT("The slot stores its item ID"), SlotItemId)) { return false; }
		for (TFieldIterator<FIntProperty> Field(SlotStruct); Field; ++Field)
		{
			if (Field->GetName().StartsWith(TEXT("LimitUses_")))
			{
				TestEqual(TEXT("A valid slot refresh after an empty slot sets the use limit immediately"),
					Field->GetPropertyValue_InContainer(Slots.GetRawPtr(0)), 3);
				UFunction* Restore = Component->FindFunction(TEXT("OnSaveExtensionsLoaded"));
				UFunction* Unequip = Component->FindFunction(TEXT("UnequipItemSlot"));
				if (!TestTrue(TEXT("The Blueprint supports restoring and unequipping"), Restore && Unequip)) { return false; }
				Component->ProcessEvent(Restore, nullptr);
				TestTrue(TEXT("Restoring a staged snapshot keeps its equipped item"),
					*SlotItemId->ContainerPtrToValuePtr<FRPGId>(Slots.GetRawPtr(0)) == ItemId);
				TestEqual(TEXT("Restoring a staged snapshot preserves the limit"), Field->GetPropertyValue_InContainer(Slots.GetRawPtr(0)), 3);

				FStructOnScope UnequipParams(Unequip);
				Component->ProcessEvent(Unequip, UnequipParams.GetStructMemory());
				Component->ProcessEvent(Restore, nullptr);
				TestTrue(TEXT("Unequipping stages the empty slot before the next save"),
					!SlotItemId->ContainerPtrToValuePtr<FRPGId>(Slots.GetRawPtr(0))->IsValid());
				return true;
			}
		}
	}
	AddError(TEXT("The slot limit field is missing"));
	return false;
}
#endif
