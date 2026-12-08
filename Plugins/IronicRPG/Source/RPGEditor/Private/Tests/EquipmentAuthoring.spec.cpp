// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Assets/EquipmentAuthoring.h"
#include "Settings/EquipmentSettings.h"
#include "Characters/CharacterAsset.h"
#include "Items/ItemAsset.h"
#include "IDetailTreeNode.h"
#include "IPropertyRowGenerator.h"
#include "PropertyHandle.h"
#include "PropertyEditorModule.h"
#include "SRPGIdAssetPicker.h"
#include "AssetRegistry/AssetData.h"
#include "Engine/AssetManager.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Text/STextBlock.h"
#include "Editor.h"
#include "Misc/AutomationTest.h"
#include "Misc/DataValidation.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

// The editor module loads after native tag registration. Reuse runtime fixture tags at test execution time.
static FGameplayTag EquipmentHandTag() { return FGameplayTag::RequestGameplayTag(TEXT("Test.IronicRPG.Equipment.Hand")); }
static FGameplayTag EquipmentBodyTag() { return FGameplayTag::RequestGameplayTag(TEXT("Test.IronicRPG.Equipment.Body")); }

namespace EquipmentRegistryTests
{
	struct FSettingsScope
	{
		TMap<FGameplayTag, FText> Previous = GetDefault<UEquipmentSettings>()->SlotTypes;
		FSettingsScope()
		{
			auto* Settings = GetMutableDefault<UEquipmentSettings>();
			Settings->SlotTypes.Reset();
			Settings->SlotTypes.Add(EquipmentHandTag(), FText::FromString(TEXT("Registry Hand")));
			Settings->SlotTypes.Add(EquipmentBodyTag(), FText::FromString(TEXT("Registry Body")));
		}
		~FSettingsScope() { GetMutableDefault<UEquipmentSettings>()->SlotTypes = Previous; }
	};

	struct FItemsScope
	{
		FString Root = TEXT("/Temp/EquipmentAuthoring/") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
		TArray<TStrongObjectPtr<UItemAsset>> Items;

		UItemAsset* Add(FName Id, FGameplayTag EquipmentTag = {})
		{
			auto* Item = NewObject<UItemAsset>(CreatePackage(*(Root / Id.ToString())), Id);
			const auto* IdProperty = FindFProperty<FStructProperty>(UItemAsset::StaticClass(), TEXT("Id"));
			*IdProperty->ContainerPtrToValuePtr<FRPGId>(Item) = FRPGId(Id);
			auto* Fragment = NewObject<UItemFragment_Equippable>(Item);
			Fragment->AllowedSlots.AddTag(EquipmentHandTag());
			if (EquipmentTag.IsValid()) { Fragment->EquipmentTags.AddTag(EquipmentTag); }
			Item->Fragments.Add(Fragment);
			Items.Emplace(Item);
			UAssetManager::Get().RegisterSpecificPrimaryAsset(Item->GetPrimaryAssetId(), FAssetData(Item));
			return Item;
		}

		~FItemsScope()
		{
			for (const auto& Item : Items) { UAssetManager::Get().UnloadPrimaryAsset(Item->GetPrimaryAssetId()); }
			UAssetManager::Get().RemovePrimaryAssetsForTypeInMountPoint(TEXT("Item"), Root);
		}
	};

	TSharedPtr<IPropertyHandle> FindField(const TArray<TSharedRef<IDetailTreeNode>>& Nodes, FName Name)
	{
		for (const auto& Node : Nodes)
		{
			const auto Handle = Node->CreatePropertyHandle();
			if (Handle && Handle->GetProperty() && Handle->GetProperty()->GetFName() == Name) { return Handle; }
			TArray<TSharedRef<IDetailTreeNode>> Children;
			Node->GetChildren(Children, true);
			if (auto Result = FindField(Children, Name)) { return Result; }
		}
		return nullptr;
	}

	TSharedPtr<SCheckBox> FindCheckBox(TSharedPtr<SWidget> Widget)
	{
		if (!Widget) { return nullptr; }
		if (Widget->GetType() == TEXT("SCheckBox")) { return StaticCastSharedPtr<SCheckBox>(Widget); }
		FChildren* Children = Widget->GetChildren();
		for (int32 Index = 0; Children && Index < Children->Num(); ++Index)
		{
			if (auto Result = FindCheckBox(Children->GetChildAt(Index))) { return Result; }
		}
		return nullptr;
	}

	bool ContainsLabel(TSharedPtr<SWidget> Widget, const FString& Label)
	{
		if (!Widget) { return false; }
		if (Widget->GetType() == TEXT("STextBlock") && StaticCastSharedPtr<STextBlock>(Widget)->GetText().ToString() == Label) { return true; }
		FChildren* Children = Widget->GetChildren();
		for (int32 Index = 0; Children && Index < Children->Num(); ++Index)
		{
			if (ContainsLabel(Children->GetChildAt(Index), Label)) { return true; }
		}
		return false;
	}

	TSharedPtr<SCheckBox> FindSlot(const TArray<TSharedRef<IDetailTreeNode>>& Nodes, const FString& Label)
	{
		for (const auto& Node : Nodes)
		{
			const auto Widgets = Node->CreateNodeWidgets();
			if (ContainsLabel(Widgets.NameWidget, Label))
			{
				if (auto Result = FindCheckBox(Widgets.ValueWidget)) { return Result; }
			}
			TArray<TSharedRef<IDetailTreeNode>> Children;
			Node->GetChildren(Children, true);
			if (auto Result = FindSlot(Children, Label)) { return Result; }
		}
		return nullptr;
	}

	TSharedRef<IPropertyRowGenerator> MakeRows(UObject* Object)
	{
		auto Rows = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"))
			.CreatePropertyRowGenerator(FPropertyRowGeneratorArgs());
		Rows->SetObjects({ Object });
		return Rows;
	}

	TSharedPtr<SRPGIdAssetPicker> FindPicker(TSharedPtr<SWidget> Widget)
	{
		if (!Widget) { return nullptr; }
		if (Widget->GetType() == TEXT("SRPGIdAssetPicker")) { return StaticCastSharedPtr<SRPGIdAssetPicker>(Widget); }
		FChildren* Children = Widget->GetChildren();
		for (int32 Index = 0; Children && Index < Children->Num(); ++Index)
		{
			if (auto Result = FindPicker(Children->GetChildAt(Index))) { return Result; }
		}
		return nullptr;
	}

	TSharedPtr<SRPGIdAssetPicker> FindDefaultPicker(const TArray<TSharedRef<IDetailTreeNode>>& Nodes)
	{
		for (const auto& Node : Nodes)
		{
			const auto Widgets = Node->CreateNodeWidgets();
			if (ContainsLabel(Widgets.NameWidget, TEXT("Default Equipment"))) { return FindPicker(Widgets.ValueWidget); }
			TArray<TSharedRef<IDetailTreeNode>> Children;
			Node->GetChildren(Children, true);
			if (auto Result = FindDefaultPicker(Children)) { return Result; }
		}
		return nullptr;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCategoryAssetPickerTypeLimitTest, "IronicRPG.Equipment.Editor.DefaultItemTypeFilter",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCategoryAssetPickerTypeLimitTest::RunTest(const FString&)
{
	EquipmentRegistryTests::FSettingsScope Settings;
	EquipmentRegistryTests::FItemsScope Items;
	const UItemAsset* DefaultItem = Items.Add(TEXT("i9788"));
	TStrongObjectPtr<UCharacterAsset> Character(NewObject<UCharacterAsset>(GetTransientPackage(), NAME_None, RF_Transactional));
	EquipmentAuthoring::SetSlotEnabled(*Character, EquipmentHandTag(), true);
	auto Rows = EquipmentRegistryTests::MakeRows(Character.Get());
	const auto Picker = EquipmentRegistryTests::FindDefaultPicker(Rows->GetRootTreeNodes());
	if (!TestTrue(TEXT("Actual default equipment picker exists"), Picker.IsValid())) { return false; }
	auto Metadata = [](UClass* Class, FName Type, FName Id)
	{
		FAssetDataTagMap Tags;
		Tags.Add(FPrimaryAssetId::PrimaryAssetTypeTag, Type.ToString());
		Tags.Add(FPrimaryAssetId::PrimaryAssetNameTag, Id.ToString());
		Tags.Add(TEXT("RPGId"), Id.ToString());
		const FName Package(*(TEXT("/Temp/EquipmentPicker/") + Id.ToString()));
		return FAssetData(Package, TEXT("/Temp/EquipmentPicker"), Id, Class->GetClassPathName(), MoveTemp(Tags));
	};
	const FAssetData Item(DefaultItem);
	const FAssetData Other = Metadata(UCharacterAsset::StaticClass(), TEXT("Character"), TEXT("c9780"));
	const FAssetData WrongClass = Metadata(UCharacterAsset::StaticClass(), TEXT("Item"), TEXT("i9781"));
	TestEqual(TEXT("Existing IdType metadata drives the picker"), Picker->LimitedType.Get(NAME_None), FName(TEXT("Item")));
	TestFalse(TEXT("Item asset is offered"), Picker->ShouldFilterAsset(Item));
	TestTrue(TEXT("Other RPG asset type is excluded even with no category filter"), Picker->ShouldFilterAsset(Other));
	TestTrue(TEXT("An Item tag cannot admit a non-ItemAsset class"), Picker->ShouldFilterAsset(WrongClass));
	Picker->SelectAsset(Other);
	TestTrue(TEXT("Wrong selection does not alter defaults"), Character->GetDefaultData().Equipment.Slots.IsEmpty());
	Picker->SelectAsset(Item);
	TestEqual(TEXT("Item selection writes its id"), Character->GetDefaultData().Equipment.Slots.FindRef(EquipmentHandTag()), DefaultItem->GetId());
	Picker->SelectAssetFromKeyboard({ Other });
	TestEqual(TEXT("Wrong keyboard selection preserves the item"),
		Character->GetDefaultData().Equipment.Slots.FindRef(EquipmentHandTag()), DefaultItem->GetId());
	Picker->Clear();
	TestTrue(TEXT("Explicit clear still works"), Character->GetDefaultData().Equipment.Slots.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentRegistryCharacterTest, "IronicRPG.Equipment.Editor.RegisteredCharacterRowsAndUndo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FEquipmentRegistryCharacterTest::RunTest(const FString&)
{
	EquipmentRegistryTests::FSettingsScope Settings;
	EquipmentRegistryTests::FItemsScope Items;
	const FRPGId DefaultItem = Items.Add(TEXT("i9788"))->GetId();
	TStrongObjectPtr<UCharacterAsset> Character(NewObject<UCharacterAsset>(GetTransientPackage(), NAME_None, RF_Transactional));
	auto Rows = EquipmentRegistryTests::MakeRows(Character.Get());
	const auto Hand = EquipmentRegistryTests::FindSlot(Rows->GetRootTreeNodes(), TEXT("Registry Hand"));
	const auto Body = EquipmentRegistryTests::FindSlot(Rows->GetRootTreeNodes(), TEXT("Registry Body"));
	if (!TestTrue(TEXT("Settings creates every slot row on an empty character"), Hand.IsValid() && Body.IsValid())) { return false; }
	TestTrue(TEXT("Opening Details does not manufacture authored slot data"), Character->GetEquipmentSlots().IsEmpty());
	Hand->ToggleCheckedState();
	if (!TestEqual(TEXT("Details checkbox enables the registered slot"), Character->GetEquipmentSlots().Num(), 1)) { return false; }
	TestEqual(TEXT("Selected stable slot identity"), Character->GetEquipmentSlots()[0].Slot, FGameplayTag(EquipmentHandTag()));
	GEditor->UndoTransaction();
	TestTrue(TEXT("Undo restores the unsupported slot"), Character->GetEquipmentSlots().IsEmpty());
	GEditor->RedoTransaction();
	TestEqual(TEXT("Redo restores support"), Character->GetEquipmentSlots().Num(), 1);
	TestTrue(TEXT("Assign default equipment"), EquipmentAuthoring::SetDefaultItem(*Character, EquipmentHandTag(), DefaultItem));
	TestEqual(TEXT("Default uses existing saved reference shape"), Character->GetDefaultData().Equipment.Slots.FindRef(EquipmentHandTag()), DefaultItem);
	TestFalse(TEXT("Cannot author a default on an unsupported slot"),
		EquipmentAuthoring::SetDefaultItem(*Character, EquipmentBodyTag(), DefaultItem));
	EquipmentAuthoring::SetSlotEnabled(*Character, EquipmentHandTag(), false);
	TestTrue(TEXT("Disabling removes its authored default"), Character->GetDefaultData().Equipment.Slots.IsEmpty());
	GEditor->UndoTransaction();
	TestEqual(TEXT("Undo restores support and its default together"), Character->GetDefaultData().Equipment.Slots.Num(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentRegistryValidationTest, "IronicRPG.Equipment.Editor.RegistryRemovalPreservesReferences",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FEquipmentRegistryValidationTest::RunTest(const FString&)
{
	EquipmentRegistryTests::FSettingsScope Settings;
	EquipmentRegistryTests::FItemsScope Items;
	const UItemAsset* Item = Items.Add(TEXT("i9788"));
	TStrongObjectPtr<UCharacterAsset> Character(NewObject<UCharacterAsset>(GetTransientPackage(), NAME_None, RF_Transactional));
	EquipmentAuthoring::SetSlotEnabled(*Character, EquipmentHandTag(), true);
	EquipmentAuthoring::SetDefaultItem(*Character, EquipmentHandTag(), Item->GetId());
	FString Error;
	TestTrue(TEXT("Registered character layout validates"), Character->ValidateEquipmentDefinitions(Error));
	TestTrue(TEXT("Registered item slots validate"), Item->ValidateDefinition(Error));
	GetMutableDefault<UEquipmentSettings>()->SlotTypes.Remove(EquipmentHandTag());
	TestFalse(TEXT("Removed slot invalidates character"), Character->ValidateEquipmentDefinitions(Error));
	TestFalse(TEXT("Removed slot invalidates item"), Item->ValidateDefinition(Error));
	TestEqual(TEXT("Removal does not rewrite defaults or saved-shaped references"), Character->GetDefaultData().Equipment.Slots.Num(), 1);
	const auto SlotRows = EquipmentAuthoring::GetSlotRows(*Character);
	TestTrue(TEXT("Unknown authored slot remains visible for repair"), SlotRows.ContainsByPredicate([](const auto& Row)
		{ return Row.Slot == EquipmentHandTag() && !Row.bRegistered; }));
	TestFalse(TEXT("Editor cannot enable a slot outside registry"), EquipmentAuthoring::SetSlotEnabled(*Character, EquipmentHandTag(), true));
	TestTrue(TEXT("Editor can explicitly remove stale configuration"), EquipmentAuthoring::SetSlotEnabled(*Character, EquipmentHandTag(), false));
	TestTrue(TEXT("Character validates after repair"), Character->ValidateEquipmentDefinitions(Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentTagAuthoringTest, "IronicRPG.Equipment.Editor.CompatibilityAndDefaults",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FEquipmentTagAuthoringTest::RunTest(const FString&)
{
	EquipmentRegistryTests::FSettingsScope Settings;
	EquipmentRegistryTests::FItemsScope Items;
	const FGameplayTag Slot = EquipmentHandTag();
	const auto Bow = FGameplayTag::RequestGameplayTag(TEXT("Test.IronicRPG.Equipment.Weapon.Bow"));
	const auto OneHanded = FGameplayTag::RequestGameplayTag(TEXT("Test.IronicRPG.Equipment.Weapon.Sword.OneHanded"));
	const UItemAsset* BowItem = Items.Add(TEXT("i9788"), Bow);
	const UItemAsset* SwordItem = Items.Add(TEXT("i9789"), OneHanded);
	TStrongObjectPtr<UCharacterAsset> Character(NewObject<UCharacterAsset>(GetTransientPackage(), NAME_None, RF_Transactional));
	EquipmentAuthoring::SetSlotEnabled(*Character, Slot, true);
	auto Rows = EquipmentRegistryTests::MakeRows(Character.Get());
	const auto& Root = Rows->GetRootTreeNodes();
	const auto Required = EquipmentRegistryTests::FindField(Root, GET_MEMBER_NAME_CHECKED(FEquipmentSlotDefinition, RequiredItemTags));
	const auto MatchMode = EquipmentRegistryTests::FindField(Root, GET_MEMBER_NAME_CHECKED(FEquipmentSlotDefinition, TagMatchMode));
	const auto Picker = EquipmentRegistryTests::FindDefaultPicker(Root);
	if (!TestTrue(TEXT("The enabled slot shows requirements, match mode and the default picker"), Required && MatchMode && Picker)) { return false; }
	TestEqual(TEXT("Requirement picker uses the compatibility namespace"), Required->GetMetaData(TEXT("Categories")), TEXT("Equipment.Compatibility"));
	TestTrue(TEXT("The compatibility root is registered"), FGameplayTag::RequestGameplayTag(TEXT("Equipment.Compatibility"), false).IsValid());
	TestTrue(TEXT("The native property handle writes the bow requirement"),
		Required->SetValueFromFormattedString(FGameplayTagContainer(Bow).ToString()) == FPropertyAccess::Success);
	TestTrue(TEXT("Requirement is saved to the enabled slot"), Character->FindEquipmentSlot(Slot)->RequiredItemTags.HasTagExact(Bow));

	TestTrue(TEXT("The default authoring command accepts a compatible item"), EquipmentAuthoring::SetDefaultItem(*Character, Slot, BowItem->GetId()));
	TestFalse(TEXT("The same command rejects an incompatible item"), EquipmentAuthoring::SetDefaultItem(*Character, Slot, SwordItem->GetId()));
	TestEqual(TEXT("Selecting an incompatible default preserves the prior item"),
		Character->GetDefaultData().Equipment.Slots.FindRef(Slot), BowItem->GetId());
	const UObject& Asset = *Character;
	FDataValidationContext Valid;
	TestTrue(TEXT("Compatible default passes asset validation"), Asset.IsDataValid(Valid) != EDataValidationResult::Invalid);

	Required->SetValueFromFormattedString(FGameplayTagContainer(OneHanded).ToString());
	FDataValidationContext Invalid;
	TestEqual(TEXT("Asset validation catches an already-authored default after a rule change"), Asset.IsDataValid(Invalid),
		EDataValidationResult::Invalid);
	TestTrue(TEXT("Asset validation reports the slot and default ID"), Invalid.GetIssues().ContainsByPredicate([&](const auto& Issue)
	{
		const FString Message = Issue.Message.ToString();
		return Message.Contains(Slot.ToString()) && Message.Contains(BowItem->GetId().ToString());
	}));
	EquipmentAuthoring::SetDefaultItem(*Character, Slot, {});
	TestTrue(TEXT("The incompatible authored default can be explicitly cleared"), Character->GetDefaultData().Equipment.Slots.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentRegistryItemPickerTest, "IronicRPG.Equipment.Editor.ItemAllowedSlotsPicker",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FEquipmentRegistryItemPickerTest::RunTest(const FString&)
{
	EquipmentRegistryTests::FSettingsScope Settings;
	TStrongObjectPtr<UItemFragment_Equippable> Fragment(NewObject<UItemFragment_Equippable>(GetTransientPackage(), NAME_None, RF_Transactional));
	auto Rows = EquipmentRegistryTests::MakeRows(Fragment.Get());
	const auto Hand = EquipmentRegistryTests::FindSlot(Rows->GetRootTreeNodes(), TEXT("Registry Hand"));
	if (!TestTrue(TEXT("Item picker offers registered settings slots"), Hand.IsValid())) { return false; }
	Hand->ToggleCheckedState();
	TestTrue(TEXT("Actual item checkbox writes the slot tag"), Fragment->AllowedSlots.HasTagExact(EquipmentHandTag()));
	GEditor->UndoTransaction();
	TestFalse(TEXT("Item selection supports Undo"), Fragment->AllowedSlots.HasTagExact(EquipmentHandTag()));
	GEditor->RedoTransaction();
	TestTrue(TEXT("Item selection supports Redo"), Fragment->AllowedSlots.HasTagExact(EquipmentHandTag()));
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEquipmentRegistryItemUncheckTest, "IronicRPG.Equipment.Editor.ItemAllowedSlotsCanUncheck",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FEquipmentRegistryItemUncheckTest::RunTest(const FString&)
{
	EquipmentRegistryTests::FSettingsScope Settings;
	TStrongObjectPtr<UItemAsset> Item(NewObject<UItemAsset>(GetTransientPackage(), NAME_None, RF_Transactional));
	auto* Fragment = NewObject<UItemFragment_Equippable>(Item.Get(), NAME_None, RF_Transactional);
	Item->Fragments.Add(Fragment);
	Fragment->AllowedSlots.AddTag(EquipmentHandTag());
	auto Rows = EquipmentRegistryTests::MakeRows(Item.Get());
	const auto Hand = EquipmentRegistryTests::FindSlot(Rows->GetRootTreeNodes(), TEXT("Registry Hand"));
	if (!TestTrue(TEXT("Instanced item fragment exposes its checked slot"), Hand.IsValid())) { return false; }
	TestTrue(TEXT("Initial checkbox state"), Hand->IsChecked());
	Hand->ToggleCheckedState();
	TestFalse(TEXT("Unchecking the last allowed slot removes its tag"), Fragment->AllowedSlots.HasTagExact(EquipmentHandTag()));
	TestFalse(TEXT("Checkbox becomes unchecked"), Hand->IsChecked());
	GEditor->UndoTransaction();
	TestTrue(TEXT("Undo restores the checked tag"), Fragment->AllowedSlots.HasTagExact(EquipmentHandTag()) && Hand->IsChecked());
	GEditor->RedoTransaction();
	TestTrue(TEXT("Redo clears the last tag again"), Fragment->AllowedSlots.IsEmpty() && !Hand->IsChecked());
	Hand->ToggleCheckedState();
	const auto Body = EquipmentRegistryTests::FindSlot(Rows->GetRootTreeNodes(), TEXT("Registry Body"));
	if (!TestTrue(TEXT("Second slot is offered"), Body.IsValid())) { return false; }
	Body->ToggleCheckedState();
	Hand->ToggleCheckedState();
	TestFalse(TEXT("One selected slot can be unchecked"), Fragment->AllowedSlots.HasTagExact(EquipmentHandTag()));
	TestTrue(TEXT("Other selected slots remain"), Fragment->AllowedSlots.HasTagExact(EquipmentBodyTag()));
	Body->ToggleCheckedState();
	TestTrue(TEXT("Removing the remaining slot leaves an empty container"), Fragment->AllowedSlots.IsEmpty());
	Hand->ToggleCheckedState();
	GetMutableDefault<UEquipmentSettings>()->SlotTypes.Remove(EquipmentHandTag());
	Rows->SetObjects({});
	Rows->SetObjects({ Item.Get() });
	const auto Stale = EquipmentRegistryTests::FindSlot(Rows->GetRootTreeNodes(), TEXT("Unregistered: ") + EquipmentHandTag().ToString());
	if (!TestTrue(TEXT("Removed registry entry can still be edited"), Stale.IsValid())) { return false; }
	Stale->ToggleCheckedState();
	TestTrue(TEXT("The last unregistered slot can also be cleared"), Fragment->AllowedSlots.IsEmpty() && !Stale->IsChecked());
	return true;
}
#endif
