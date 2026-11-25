// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Characters/CharacterAsset.h"
#include "Characters/CharacterStateTreeConfig.h"
#include "StateTree.h"
#include "StateTreeDelegates.h"
#include "IDetailTreeNode.h"
#include "IPropertyRowGenerator.h"
#include "PropertyHandle.h"
#include "PropertyEditorModule.h"
#include "Misc/AutomationTest.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"
#include "UObject/StructOnScope.h"
#include "AssetRegistry/AssetBundleData.h"
#include "Serialization/MemoryReader.h"
#include "Serialization/MemoryWriter.h"
#include "Serialization/ObjectAndNameAsStringProxyArchive.h"

namespace
{
	TSharedPtr<IPropertyHandle> FindConfigProperty(const TArray<TSharedRef<IDetailTreeNode>>& Nodes, FName Name, const FString& PathFragment = {})
	{
		for (const TSharedRef<IDetailTreeNode>& Node : Nodes)
		{
			TSharedPtr<IPropertyHandle> Handle = Node->CreatePropertyHandle();
			if (Handle && Handle->GetProperty() && Handle->GetProperty()->GetFName() == Name
				&& Handle->GeneratePathToProperty().Contains(PathFragment)) { return Handle; }
			TArray<TSharedRef<IDetailTreeNode>> Children;
			Node->GetChildren(Children, true);
			if (TSharedPtr<IPropertyHandle> Found = FindConfigProperty(Children, Name, PathFragment)) { return Found; }
		}
		return nullptr;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharacterStateTreeAuthoring, "IronicRPG.RPGEditor.CharacterStateTreeConfiguration.Authoring",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharacterStateTreeAuthoring::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UStateTree> Tree(NewObject<UStateTree>());
	FInstancedPropertyBag& Defaults = const_cast<FInstancedPropertyBag&>(Tree->GetDefaultParameters());
	Defaults.AddProperty(TEXT("AuthoringValue"), EPropertyBagPropertyType::Float);
	Defaults.SetValueFloat(TEXT("AuthoringValue"), 10);
	auto Scope = MakeShared<FStructOnScope>(FCharacterStateTreeConfig::StaticStruct());
	auto& Config = *reinterpret_cast<FCharacterStateTreeConfig*>(Scope->GetStructMemory());
	Config.Root.StateTree = Tree.Get();
	FPropertyEditorModule& Editor = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
	TSharedRef<IPropertyRowGenerator> Rows = Editor.CreatePropertyRowGenerator(FPropertyRowGeneratorArgs());
	Rows->SetStructure(Scope);
	if (!TestNotNull(TEXT("The customization installs the selected tree's parameter layout"), Config.Root.Parameters.FindPropertyDescByName(TEXT("AuthoringValue")))) { return false; }
	TestEqual(TEXT("The installed customization automatically populates the selected tree's parameters"),
		Config.Root.Parameters.GetValueFloat(TEXT("AuthoringValue")).GetValue(), 10.0f);
	TSharedPtr<IPropertyHandle> ValueHandle = FindConfigProperty(Rows->GetRootTreeNodes(), TEXT("AuthoringValue"));
	if (!TestTrue(TEXT("The parameter has an actual editable property row"), ValueHandle.IsValid())) { return false; }
	const FGuid Id = Config.Root.Parameters.FindPropertyDescByName(TEXT("AuthoringValue"))->ID;
	Config.Root.SetPropertyOverridden(Id, true);
	TestTrue(TEXT("The row writes the character definition rather than the shared tree"), ValueHandle->SetValue(42.0f) == FPropertyAccess::Success);
	TestEqual(TEXT("The editor row stores the parameter override"), Config.Root.Parameters.GetValueFloat(TEXT("AuthoringValue")).GetValue(), 42.0f);
	TestEqual(TEXT("The referenced tree's default is unaffected"), Defaults.GetValueFloat(TEXT("AuthoringValue")).GetValue(), 10.0f);
	Defaults.SetValueFloat(TEXT("AuthoringValue"), 20);
	UE::StateTree::Delegates::OnPostCompile.Broadcast(*Tree);
	TestEqual(TEXT("Recompilation retains explicit overrides"), Config.Root.Parameters.GetValueFloat(TEXT("AuthoringValue")).GetValue(), 42.0f);
	Config.Root.SetPropertyOverridden(Id, false);
	TestEqual(TEXT("Removing an override adopts the newly compiled default"), Config.Root.Parameters.GetValueFloat(TEXT("AuthoringValue")).GetValue(), 20.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharacterLinkedStateTreeAuthoring, "IronicRPG.RPGEditor.CharacterStateTreeConfiguration.LinkedAuthoring",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharacterLinkedStateTreeAuthoring::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UCharacterAsset> Asset(NewObject<UCharacterAsset>());
	TStrongObjectPtr<UStateTree> Root(NewObject<UStateTree>());
	TStrongObjectPtr<UStateTree> Child(NewObject<UStateTree>());
	FInstancedPropertyBag& RootDefaults = const_cast<FInstancedPropertyBag&>(Root->GetDefaultParameters());
	FInstancedPropertyBag& ChildDefaults = const_cast<FInstancedPropertyBag&>(Child->GetDefaultParameters());
	RootDefaults.AddProperty(TEXT("SharedName"), EPropertyBagPropertyType::Float);
	RootDefaults.SetValueFloat(TEXT("SharedName"), 10);
	ChildDefaults.AddProperty(TEXT("SharedName"), EPropertyBagPropertyType::Float);
	ChildDefaults.SetValueFloat(TEXT("SharedName"), 20);
	auto* Property = FindFProperty<FStructProperty>(UCharacterAsset::StaticClass(), TEXT("StateTreeConfig"));
	FCharacterStateTreeConfig& Config = *Property->ContainerPtrToValuePtr<FCharacterStateTreeConfig>(Asset.Get());
	Config.Root.StateTree = Root.Get();
	Config.LinkedOverrides.AddDefaulted_GetRef().Reference.StateTree = Child.Get();
	FPropertyEditorModule& Editor = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
	TSharedRef<IPropertyRowGenerator> Rows = Editor.CreatePropertyRowGenerator(FPropertyRowGeneratorArgs());
	Rows->SetObjects({ Asset.Get() });
	FRPGStateTreeReference& Reference = Config.LinkedOverrides[0].Reference;
	const FPropertyBagPropertyDesc* Desc = Reference.Parameters.FindPropertyDescByName(TEXT("SharedName"));
	if (!TestNotNull(TEXT("A linked reference inside the character asset array receives its parameter layout"), Desc)) { return false; }
	const FGuid Id = Desc->ID;
	TSharedPtr<IPropertyHandle> Value = FindConfigProperty(Rows->GetRootTreeNodes(), TEXT("SharedName"), TEXT("LinkedOverrides"));
	if (!TestTrue(TEXT("The linked reference exposes an editable parameter row"), Value.IsValid())) { return false; }
	Reference.SetPropertyOverridden(Id, true);
	TestTrue(TEXT("The linked parameter can be edited through its actual row"), Value->SetValue(75.0f) == FPropertyAccess::Success);
	TestEqual(TEXT("The linked reference stores the edited value"), Reference.Parameters.GetValueFloat(TEXT("SharedName")).GetValue(), 75.0f);
	TestEqual(TEXT("The same-named root parameter remains independent"), Config.Root.Parameters.GetValueFloat(TEXT("SharedName")).GetValue(), 10.0f);
	TestEqual(TEXT("The shared child asset default remains unchanged"), ChildDefaults.GetValueFloat(TEXT("SharedName")).GetValue(), 20.0f);
	ChildDefaults.SetValueFloat(TEXT("SharedName"), 30);
	UE::StateTree::Delegates::OnPostCompile.Broadcast(*Child);
	TestEqual(TEXT("Recompiling the child preserves its explicit override"), Reference.Parameters.GetValueFloat(TEXT("SharedName")).GetValue(), 75.0f);
	Reference.SetPropertyOverridden(Id, false);
	TestEqual(TEXT("Disabling the child override inherits its updated default"), Reference.Parameters.GetValueFloat(TEXT("SharedName")).GetValue(), 30.0f);
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharacterStateTreeBundles, "IronicRPG.RPGEditor.CharacterStateTreeConfiguration.LegacyAndBundles",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharacterStateTreeBundles::RunTest(const FString& Parameters)
{
	UCharacterAsset* Existing = LoadObject<UCharacterAsset>(nullptr, TEXT("/Game/DataAssets/Character/DA_TestEnemy.DA_TestEnemy"));
	if (!TestNotNull(TEXT("An existing production character definition loads without resaving"), Existing)) { return false; }
	TestFalse(TEXT("Its legacy single-tree reference is available through the new configuration"), Existing->GetStateTreeConfig().Root.StateTree.IsNull());
	TStrongObjectPtr<UCharacterAsset> Asset(NewObject<UCharacterAsset>());
	auto* Property = FindFProperty<FStructProperty>(UCharacterAsset::StaticClass(), TEXT("StateTreeConfig"));
	FCharacterStateTreeConfig& Config = *Property->ContainerPtrToValuePtr<FCharacterStateTreeConfig>(Asset.Get());
	Config.Root.StateTree = TSoftObjectPtr<UStateTree>(FSoftObjectPath(TEXT("/Game/Test/Root.Root")));
	FRPGLinkedStateTreeOverride& Item = Config.LinkedOverrides.AddDefaulted_GetRef();
	Item.Reference.StateTree = TSoftObjectPtr<UStateTree>(FSoftObjectPath(TEXT("/Game/Test/Custom.Custom")));
	Asset->UpdateAssetBundleData();
	auto* BundleProperty = FindFProperty<FStructProperty>(UCharacterAsset::StaticClass(), TEXT("AssetBundleData"));
	FAssetBundleData& Bundles = *BundleProperty->ContainerPtrToValuePtr<FAssetBundleData>(Asset.Get());
	FAssetBundleEntry* Character = Bundles.FindEntry(TEXT("Character"));
	if (!TestNotNull(TEXT("Nested soft references contribute to the Character asset bundle"), Character)) { return false; }
	TestTrue(TEXT("Root reference is included in the bundle"), Character->AssetPaths.Contains(Config.Root.StateTree.ToSoftObjectPath().GetAssetPath()));
	TestTrue(TEXT("Linked overrides are included in the bundle"), Character->AssetPaths.Contains(Item.Reference.StateTree.ToSoftObjectPath().GetAssetPath()));
	Config.Root.Parameters.AddProperty(TEXT("StoredValue"), EPropertyBagPropertyType::Float);
	Config.Root.Parameters.SetValueFloat(TEXT("StoredValue"), 45);
	const FGuid Id = Config.Root.Parameters.FindPropertyDescByName(TEXT("StoredValue"))->ID;
	Config.Root.SetPropertyOverridden(Id, true);
	Item.Reference.Parameters = Config.Root.Parameters;
	Item.Reference.PropertyOverrides = { Id };
	Item.Reference.Parameters.SetValueFloat(TEXT("StoredValue"), 90);
	TArray<uint8> Bytes;
	{
		FMemoryWriter Writer(Bytes);
		FObjectAndNameAsStringProxyArchive Archive(Writer, false);
		FCharacterStateTreeConfig::StaticStruct()->SerializeItem(Archive, &Config, nullptr);
	}
	FCharacterStateTreeConfig Restored;
	{
		FMemoryReader Reader(Bytes);
		FObjectAndNameAsStringProxyArchive Archive(Reader, false);
		FCharacterStateTreeConfig::StaticStruct()->SerializeItem(Archive, &Restored, nullptr);
	}
	TestEqual(TEXT("Soft root path survives serialization"), Restored.Root.StateTree.ToSoftObjectPath(), Config.Root.StateTree.ToSoftObjectPath());
	TestTrue(TEXT("Parameter override identity survives serialization"), Restored.Root.PropertyOverrides.Contains(Id));
	TestEqual(TEXT("Root parameter values survive serialization"), Restored.Root.Parameters.GetValueFloat(TEXT("StoredValue")).GetValue(), 45.0f);
	TestEqual(TEXT("Linked parameter values remain independent after serialization"),
		Restored.LinkedOverrides[0].Reference.Parameters.GetValueFloat(TEXT("StoredValue")).GetValue(), 90.0f);

	return true;
}
#endif
