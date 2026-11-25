// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS

#include "Characters/CharacterAppearanceAsset.h"
#include "Characters/CharacterAsset.h"
#include "AssetRegistry/AssetBundleData.h"
#include "Engine/AssetManager.h"
#include "IDetailTreeNode.h"
#include "IPropertyRowGenerator.h"
#include "PropertyEditorModule.h"
#include "PropertyHandle.h"
#include "Misc/AutomationTest.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

namespace CharacterAppearanceAuthoring
{
	TSharedPtr<IPropertyHandle> FindProperty(const TArray<TSharedRef<IDetailTreeNode>>& Nodes, FName Name)
	{
		for (const auto& Node : Nodes)
		{
			const auto Handle = Node->CreatePropertyHandle();
			if (Handle && Handle->GetProperty() && Handle->GetProperty()->GetFName() == Name) { return Handle; }
			TArray<TSharedRef<IDetailTreeNode>> Children;
			Node->GetChildren(Children, true);
			if (auto Result = FindProperty(Children, Name)) { return Result; }
		}
		return nullptr;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAppearanceBundlesTest, "IronicRPG.Appearance.Editor.NestedBundlesAndTypeRegistration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAppearanceBundlesTest::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UCharacterAppearanceAsset> Asset(NewObject<UCharacterAppearanceAsset>());
	Asset->MainMesh = FSoftObjectPath(TEXT("/Game/Test/Main.Main"));
	Asset->AssemblyMode = ECharacterAppearanceAssembly::Modular;
	auto& Part = Asset->Parts.AddDefaulted_GetRef();
	Part.Mesh = FSoftObjectPath(TEXT("/Game/Test/Shirt.Shirt"));
	Part.MaterialOverrides.AddDefaulted_GetRef().Material = FSoftObjectPath(TEXT("/Game/Test/Cloth.Cloth"));
	Part.MaterialOverrides[0].Parameters.TextureParameters.AddDefaulted_GetRef().Value = FSoftObjectPath(TEXT("/Game/Test/DyeTexture.DyeTexture"));
	Asset->Attachments.AddDefaulted_GetRef().Mesh = FSoftObjectPath(TEXT("/Game/Test/Hat.Hat"));
	Asset->Icon = FSoftObjectPath(TEXT("/Game/Test/Icon.Icon"));
	Asset->UpdateAssetBundleData();
	const auto Property = FindFProperty<FStructProperty>(UCharacterAppearanceAsset::StaticClass(), TEXT("AssetBundleData"));
	auto& Bundles = *Property->ContainerPtrToValuePtr<FAssetBundleData>(Asset.Get());
	const FAssetBundleEntry* Appearance = Bundles.FindEntry(TEXT("Appearance"));
	if (!TestNotNull(TEXT("Appearance bundle exists"), Appearance)) { return false; }
	for (const FString Name : { TEXT("Main"), TEXT("Shirt"), TEXT("Cloth"), TEXT("Hat"), TEXT("DyeTexture") })
	{
		TestTrue(*FString::Printf(TEXT("Nested resource %s is in the bundle"), *Name),
			Appearance->AssetPaths.Contains(FSoftObjectPath(TEXT("/Game/Test/") + Name + TEXT(".") + Name).GetAssetPath()));
	}
	const FAssetBundleEntry* UI = Bundles.FindEntry(TEXT("UI"));
	TestNotNull(TEXT("UI icon has a separate bundle"), UI);
	FPrimaryAssetTypeInfo Info;
	TestTrue(TEXT("Appearance is registered with the AssetManager"), UAssetManager::Get().GetPrimaryAssetTypeInfo(TEXT("Appearance"), Info));
	TestEqual(TEXT("Appearance has an explicit cook policy"), Info.Rules.CookRule, EPrimaryAssetCookRule::AlwaysCook);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAppearanceDetailsTest, "IronicRPG.Appearance.Editor.ActualDetailsProperties",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAppearanceDetailsTest::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UCharacterAppearanceAsset> Asset(NewObject<UCharacterAppearanceAsset>());
	Asset->AssemblyMode = ECharacterAppearanceAssembly::Modular;
	auto& Part = Asset->Parts.AddDefaulted_GetRef();
	const FGameplayTag PartSlot = FGameplayTag::RequestGameplayTag(TEXT("Test.Appearance.UpperBody"));
	Part.SlotTag = PartSlot;
	Part.MaterialOverrides.AddDefaulted();
	Asset->Attachments.AddDefaulted();
	auto& Module = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
	const auto Rows = Module.CreatePropertyRowGenerator(FPropertyRowGeneratorArgs());
	Rows->SetObjects({ Asset.Get() });
	for (const FName Name : { FName("MainMesh"), FName("SlotTag"), FName("MaterialSlotName"), FName("SocketName") })
	{
		TestTrue(*FString::Printf(TEXT("Customized Details retains property %s"), *Name.ToString()),
			CharacterAppearanceAuthoring::FindProperty(Rows->GetRootTreeNodes(), Name).IsValid());
	}
	const auto Mode = CharacterAppearanceAuthoring::FindProperty(Rows->GetRootTreeNodes(), TEXT("AssemblyMode"));
	if (!TestTrue(TEXT("Mode is editable through its real property row"), Mode.IsValid())) { return false; }
	TestEqual(TEXT("The editor can switch to whole mode"),
		Mode->SetValue(static_cast<uint8>(ECharacterAppearanceAssembly::Whole)), FPropertyAccess::Success);
	TestEqual(TEXT("Switching mode retains authored modular data"), Asset->Parts.Num(), 1);
	TestEqual(TEXT("Part selection survives the mode change"), Asset->Parts[0].SlotTag, PartSlot);
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharacterDefaultAppearanceDetailsTest, "IronicRPG.Appearance.Editor.CharacterDefaultAppearancePlacement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharacterDefaultAppearanceDetailsTest::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UCharacterAsset> Character(NewObject<UCharacterAsset>());
	TStrongObjectPtr<UCharacterAppearanceAsset> Appearance(NewObject<UCharacterAppearanceAsset>());
	FindFProperty<FEnumProperty>(UCharacterAsset::StaticClass(), TEXT("ModelMode"))->GetUnderlyingProperty()->SetIntPropertyValue(
		FindFProperty<FEnumProperty>(UCharacterAsset::StaticClass(), TEXT("ModelMode"))->ContainerPtrToValuePtr<void>(Character.Get()), int64(1));
	auto& Module = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
	const auto Rows = Module.CreatePropertyRowGenerator(FPropertyRowGeneratorArgs());
	Rows->SetObjects({ Character.Get() });
	TSharedPtr<IPropertyHandle> NestedAppearance;
	int32 AppearanceCount = 0;
	int32 LegacyMeshCount = 0;
	int32 SavedSelectionCount = 0;
	TFunction<void(const TArray<TSharedRef<IDetailTreeNode>>&, bool)> Visit;
	Visit = [&](const TArray<TSharedRef<IDetailTreeNode>>& Nodes, bool bInsideDefaults)
	{
		for (const auto& Node : Nodes)
		{
			const auto Handle = Node->CreatePropertyHandle();
			const FName Name = Handle && Handle->GetProperty() ? Handle->GetProperty()->GetFName() : NAME_None;
			if (Name == TEXT("DefaultAppearanceId"))
			{
				++AppearanceCount;
				if (bInsideDefaults) { NestedAppearance = Handle; }
			}
			if (Name == TEXT("CharacterMesh")) { ++LegacyMeshCount; }
			if (Name == TEXT("AppearanceId")) { ++SavedSelectionCount; }
			TArray<TSharedRef<IDetailTreeNode>> Children;
			Node->GetChildren(Children, true);
			Visit(Children, bInsideDefaults || Name == TEXT("DefaultData"));
		}
	};
	Visit(Rows->GetRootTreeNodes(), false);
	TestEqual(TEXT("Default Appearance has exactly one authoring row"), AppearanceCount, 1);
	TestEqual(TEXT("Character defaults no longer expose the legacy skeletal mesh"), LegacyMeshCount, 0);
	TestEqual(TEXT("Persistent instance selection is not a second character default"), SavedSelectionCount, 0);
	if (!TestTrue(TEXT("Default Appearance is inside Default Data"), NestedAppearance.IsValid())) { return false; }
	const auto IdHandle = NestedAppearance->GetChildHandle(TEXT("Id"));
	if (!TestTrue(TEXT("Default Appearance exposes an RPG Id"), IdHandle.IsValid())) { return false; }
	TestEqual(TEXT("The nested row edits the definition RPG Id"), IdHandle->SetValue(FName(TEXT("ap_preview"))), FPropertyAccess::Success);
	TestEqual(TEXT("Runtime reads the selected RPG Id"), Character->GetDefaultAppearanceId(), FRPGId(TEXT("ap_preview")));
	TestEqual(TEXT("Clearing the RPG Id succeeds"), IdHandle->SetValue(NAME_None), FPropertyAccess::Success);
	TestFalse(TEXT("Clearing restores an empty default Id"), Character->GetDefaultAppearanceId().IsValid());
	TStrongObjectPtr<UCharacterAsset> SimpleCharacter(NewObject<UCharacterAsset>());
	Rows->SetObjects({ SimpleCharacter.Get() });
	AppearanceCount = LegacyMeshCount = SavedSelectionCount = 0;
	Visit(Rows->GetRootTreeNodes(), false);
	TestEqual(TEXT("Simple authoring exposes its skeletal mesh"), LegacyMeshCount, 1);
	TestEqual(TEXT("Simple authoring requires no appearance selection"), AppearanceCount, 0);

	return true;
}
#endif
