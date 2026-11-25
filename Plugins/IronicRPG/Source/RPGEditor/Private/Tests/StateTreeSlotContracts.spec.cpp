// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Tests/StateTreeSlotContractTestTypes.h"
#include "StateTreeSlotEditorExtension.h"
#include "Characters/CharacterAsset.h"
#include "Characters/CharacterStateTreeConfig.h"
#include "StateTreeEditorData.h"
#include "StateTreeState.h"
#include "StateTreeCompiler.h"
#include "StateTreeCompilerLog.h"
#include "Components/StateTreeAIComponentSchema.h"
#include "AIController.h"
#include "Engine/World.h"
#include "Engine/Engine.h"
#include "Misc/AutomationTest.h"
#include "Misc/Paths.h"
#include "Misc/PackageName.h"
#include "HAL/FileManager.h"
#include "UObject/SavePackage.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"
#include "UObject/StructOnScope.h"
#include "PropertyEditorModule.h"
#include "IPropertyRowGenerator.h"
#include "IDetailTreeNode.h"
#include "IDetailsView.h"
#include "IDetailCustomization.h"
#include "DetailLayoutBuilder.h"
#include "PropertyPath.h"
#include "PropertyHandle.h"


namespace SlotContractTests
{
	FGameplayTag ParentTag() { return FGameplayTag::RequestGameplayTag(TEXT("AI.Behavior")); }
	FGameplayTag Tag() { return FGameplayTag::RequestGameplayTag(TEXT("AI.Behavior.NonCombat")); }
	UStateTree* Leaf(FName Name)
	{
		auto* Tree = NewObject<UStateTree>(GetTransientPackage(), Name);
		auto* Data = NewObject<UStateTreeEditorData>(Tree); Tree->EditorData = Data;
		Data->Schema = NewObject<UStateTreeAIComponentSchema>(Data);
		auto* Property = FindFProperty<FStructProperty>(UStateTreeEditorData::StaticClass(), TEXT("RootParameterPropertyBag"));
		auto& Bag = *Property->ContainerPtrToValuePtr<FInstancedPropertyBag>(Data);
		Bag.AddProperty(TEXT("Value"), EPropertyBagPropertyType::Float); Bag.SetValueFloat(TEXT("Value"), 42);
		auto& Task = Data->AddSubTree(Name).AddTask<FSlotHoldTask>();
		Data->AddPropertyBinding(FPropertyBindingPath(Data->GetRootParametersGuid(), TEXT("Value")),
			FPropertyBindingPath(Task.ID, TEXT("Value")));
		FStateTreeCompilerLog Log; FStateTreeCompiler Compiler(Log);
		return Compiler.Compile(*Tree) ? Tree : nullptr;
	}
	UStateTree* Root(UStateTree* Child, EStateTreeSlotRequirement Requirement, UObject* Outer = nullptr, FGameplayTag SlotTag = Tag())
	{
		auto* Tree = NewObject<UStateTree>(Outer ? Outer : GetTransientPackage(), Outer ? FName(TEXT("SlotRoot")) : NAME_None);
		auto* Data = NewObject<UStateTreeEditorData>(Tree); Tree->EditorData = Data;
		Data->Schema = NewObject<UStateTreeAIComponentSchema>(Data);
		auto& Root = Data->AddSubTree(TEXT("Root"));
		auto& Link = Root.AddChildState(TEXT("Behavior"), EStateTreeStateType::LinkedAsset);
		Link.Tag = SlotTag; Link.SetLinkedStateAsset(Child);
		Root.AddChildState(TEXT("Fallback")).AddTask<FSlotHoldTask>();
		Data->GetOrCreateExtension<UStateTreeSlotEditorExtension>()->SetRequirement(Link, Requirement);
		FStateTreeCompilerLog Log; FStateTreeCompiler Compiler(Log);
		return Compiler.Compile(*Tree) ? Tree : nullptr;
	}
	bool Active(FAutomationTestBase& Test, UStateTree& Root, const FStateTreeReferenceOverrides& Overrides, FName Expected,
		TOptional<float> ExpectedValue = {})
	{
		const auto Values = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(true)
			.CreateNavigation(false).CreateAISystem(true).ShouldSimulatePhysics(false).CreateFXSystem(false);
		UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
		GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
		auto* Controller = World->SpawnActor<AAIController>();
		auto* Pawn = World->SpawnActor<APawn>(); Controller->Possess(Pawn);
		bool bSuccess;
		{
			FStateTreeInstanceData Data;
			FStateTreeExecutionContext Context(*Controller, Root, Data);
			Context.SetContextDataByName(TEXT("AIController"), FStateTreeDataView(Controller));
			Context.SetContextDataByName(TEXT("Actor"), FStateTreeDataView(Pawn));
			Context.SetLinkedStateTreeOverrides(Overrides);
			bSuccess = Test.TestTrue(TEXT("The configured execution stays running"), Context.Start() == EStateTreeRunStatus::Running);
			bSuccess &= Test.TestTrue(TEXT("Selection enters the intended branch"), Context.GetActiveStateNames().Contains(Expected));
			for (int32 Index = 0; Index < 5; ++Index) { Context.Tick(0.1f); }
			bSuccess &= Test.TestTrue(TEXT("The selected branch does not loop into an empty task"), Context.GetActiveStateNames().Contains(Expected));
			if (ExpectedValue.IsSet())
			{
				bool bFound = false;
				for (int32 Index = 0; Index < Data.Num(); ++Index)
				{
					if (!Data.IsObject(Index) && Data.GetMutableStruct(Index).GetScriptStruct() == FSlotHoldData::StaticStruct())
					{
						bFound = true;
						Test.TestEqual(TEXT("Linked-state authored parameter values are preserved"),
							Data.GetMutableStruct(Index).GetPtr<FSlotHoldData>()->Value, ExpectedValue.GetValue());
					}
				}
				Test.TestTrue(TEXT("The leaf task has runtime instance data"), bFound);
			}
			Context.Stop();
		}
		World->DestroyWorld(false); GEngine->DestroyWorldContext(World); return bSuccess;
	}
	TSharedPtr<IPropertyHandle> FindProperty(const TArray<TSharedRef<IDetailTreeNode>>& Nodes, FName Name)
	{
		for (const auto& Node : Nodes)
		{
			auto Handle = Node->CreatePropertyHandle();
			if (Handle && Handle->GetProperty() && Handle->GetProperty()->GetFName() == Name) { return Handle; }
			TArray<TSharedRef<IDetailTreeNode>> Children; Node->GetChildren(Children, true);
			if (auto Found = FindProperty(Children, Name)) { return Found; }
		}
		return nullptr;
	}
	FString Mount()
	{
		const FString Path = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Tests/SlotContracts/"));
		IFileManager::Get().MakeDirectory(*Path, true);
		FPackageName::RegisterMountPoint(TEXT("/SlotContractTests/"), Path);
		return Path;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSlotModesTest, "IronicRPG.RPGEditor.SlotContracts.Runtime.Modes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSlotModesTest::RunTest(const FString& Parameters)
{
	using namespace SlotContractTests;
	TStrongObjectPtr<UStateTree> Default(Leaf(TEXT("DefaultBehavior"))), Replacement(Leaf(TEXT("ReplacementBehavior")));
	TStrongObjectPtr<UStateTree> Tree(Root(Default.Get(), EStateTreeSlotRequirement::Optional));
	if (!TestNotNull(TEXT("Optional tree compiles"), Tree.Get())) { return false; }
	FCharacterStateTreeConfig Config; Config.Root.StateTree = Tree.Get();
	FStateTreeReference Ref; FStateTreeReferenceOverrides Overrides; FString Error;
	TestTrue(TEXT("An omitted override inherits the default"), Config.BuildReferences(Ref, Overrides, Error));
	Active(*this, *Tree, Overrides, TEXT("DefaultBehavior"));
	auto& Item = Config.LinkedOverrides.AddDefaulted_GetRef(); Item.StateTag = Tag();
	Item.Mode = EStateTreeSlotMode::Disabled;
	Item.Reference.StateTree = TSoftObjectPtr<UStateTree>(FSoftObjectPath(TEXT("/Game/DoesNotExist.Unused")));
	TestTrue(TEXT("Disabled ignores a retained replacement path"), Config.BuildReferences(Ref, Overrides, Error));
	Active(*this, *Tree, Overrides, TEXT("Fallback"));
	TArray<FSoftObjectPath> Paths; Config.GetAssetPaths(Paths);
	TestEqual(TEXT("A disabled replacement is not requested by the config loader"), Paths.Num(), 1);
	Item.Mode = EStateTreeSlotMode::Replace; Item.Reference.StateTree = Replacement.Get();
	TestTrue(TEXT("Replace selects a new child"), Config.BuildReferences(Ref, Overrides, Error));
	Active(*this, *Tree, Overrides, TEXT("ReplacementBehavior"));
	Item.Mode = EStateTreeSlotMode::Inherit;
	TestTrue(TEXT("Inherit ignores retained replacement data"), Config.BuildReferences(Ref, Overrides, Error));
	Active(*this, *Tree, Overrides, TEXT("DefaultBehavior"));
	TStrongObjectPtr<UStateTree> Empty(Root(nullptr, EStateTreeSlotRequirement::Optional));
	Config.Root.StateTree = Empty.Get(); Config.LinkedOverrides.Reset();
	TestTrue(TEXT("Optional with no default needs no character entry"), Config.BuildReferences(Ref, Overrides, Error));
	Active(*this, *Empty, Overrides, TEXT("Fallback"));
	TStrongObjectPtr<UStateTree> Required(Root(Default.Get(), EStateTreeSlotRequirement::Required));
	Config.Root.StateTree = Required.Get();
	auto& Blocked = Config.LinkedOverrides.AddDefaulted_GetRef(); Blocked.StateTag = Tag(); Blocked.Mode = EStateTreeSlotMode::Disabled;
	TestFalse(TEXT("Required slots cannot be disabled"), Config.BuildReferences(Ref, Overrides, Error));
	TestTrue(TEXT("Required failure is actionable"), Error.Contains(TEXT("cannot be disabled")));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSlotHierarchyTest, "IronicRPG.RPGEditor.SlotContracts.Runtime.HierarchyAndParameters",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSlotHierarchyTest::RunTest(const FString& Parameters)
{
	using namespace SlotContractTests;
	TStrongObjectPtr<UStateTree> LeafTree(Leaf(TEXT("NestedLeaf")));
	TStrongObjectPtr<UStateTree> Inner(Root(LeafTree.Get(), EStateTreeSlotRequirement::Optional, nullptr, Tag()));
	auto* Data = CastChecked<UStateTreeEditorData>(Inner->EditorData);
	auto* Link = Data->SubTrees[0]->Children[0].Get();
	Link->Parameters.Parameters.SetValueFloat(TEXT("Value"), 17);
	Link->Parameters.PropertyOverrides.Add(Link->Parameters.Parameters.FindPropertyDescByName(TEXT("Value"))->ID);
	FStateTreeCompilerLog Log; FStateTreeCompiler Compiler(Log);
	if (!TestTrue(TEXT("A linked-state parameter override compiles"), Compiler.Compile(*Inner))) { return false; }
	TStrongObjectPtr<UStateTree> Tree(Root(Inner.Get(), EStateTreeSlotRequirement::Optional, nullptr, ParentTag()));
	FCharacterStateTreeConfig Config; Config.Root.StateTree = Tree.Get();
	auto& Parent = Config.LinkedOverrides.AddDefaulted_GetRef(); Parent.StateTag = ParentTag();
	Parent.Reference.StateTree = Inner.Get();
	FStateTreeReference Ref; FStateTreeReferenceOverrides Overrides; FString Error;
	TestTrue(TEXT("A parent replacement with a child slot validates"), Config.BuildReferences(Ref, Overrides, Error));
	Active(*this, *Tree, Overrides, TEXT("NestedLeaf"), 17);
	Config.LinkedOverrides[0].Mode = EStateTreeSlotMode::Disabled;
	auto& Retained = Config.LinkedOverrides.AddDefaulted_GetRef(); Retained.StateTag = Tag();
	TestTrue(TEXT("Disabled parent preserves inactive child settings without requiring a replacement"), Config.BuildReferences(Ref, Overrides, Error));
	Active(*this, *Tree, Overrides, TEXT("Fallback"));
	auto& Unknown = Config.LinkedOverrides.AddDefaulted_GetRef();
	Unknown.StateTag = FGameplayTag::RequestGameplayTag(TEXT("AI.StateTree.TagsChanged")); Unknown.Mode = EStateTreeSlotMode::Inherit;
	TestFalse(TEXT("A genuinely unknown slot is still rejected"), Config.BuildReferences(Ref, Overrides, Error));
	TestNull(TEXT("Failure clears the root output"), Ref.GetStateTree());
	TestTrue(TEXT("Failure clears runtime overrides"), Overrides.GetOverrideItems().IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSlotAuthoringTest, "IronicRPG.RPGEditor.SlotContracts.Authoring",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSlotAuthoringTest::RunTest(const FString& Parameters)
{
	using namespace SlotContractTests;
	TStrongObjectPtr<UStateTree> Tree(Root(nullptr, EStateTreeSlotRequirement::Optional));
	if (!Tree) { return false; }
	auto* Data = CastChecked<UStateTreeEditorData>(Tree->EditorData);
	auto* Link = Data->SubTrees[0]->Children[0].Get();
	auto* Extension = Data->GetExtension<UStateTreeSlotEditorExtension>();
	TestTrue(TEXT("The compiled payload contains the optional contract"),
		Tree->GetExtension<UStateTreeSlotContracts>()->GetRequirement(Link->ID) == EStateTreeSlotRequirement::Optional);
	TStrongObjectPtr<UCharacterAsset> Asset(NewObject<UCharacterAsset>());
	auto* Property = FindFProperty<FStructProperty>(UCharacterAsset::StaticClass(), TEXT("StateTreeConfig"));
	auto& Config = *Property->ContainerPtrToValuePtr<FCharacterStateTreeConfig>(Asset.Get()); Config.Root.StateTree = Tree.Get();
	auto& PropertyEditor = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
	auto Rows = PropertyEditor.CreatePropertyRowGenerator(FPropertyRowGeneratorArgs()); Rows->SetObjects({ Asset.Get() });
	if (!TestEqual(TEXT("The real config details generate a slot row"), Config.LinkedOverrides.Num(), 1)) { return false; }
	TestTrue(TEXT("Generated entries inherit rather than replacing with null"), Config.LinkedOverrides[0].Mode == EStateTreeSlotMode::Inherit);
	TestFalse(TEXT("The row knows this slot is optional"), Config.LinkedOverrides[0].bSlotRequired);
	// Slot discovery requests the next-frame Details rebuild; mirror the generator's ForceRefresh path.
	Rows->SetObjects({ Asset.Get() });
	auto Mode = FindProperty(Rows->GetRootTreeNodes(), TEXT("Mode"));
	if (!TestTrue(TEXT("A real Mode property row exists"), Mode.IsValid())) { return false; }
	TestTrue(TEXT("The row can author explicit disable"), Mode->SetValue(static_cast<uint8>(EStateTreeSlotMode::Disabled)) == FPropertyAccess::Success);
	FStateTreeReference Ref; FStateTreeReferenceOverrides Overrides; FString Error;
	TestTrue(TEXT("The edited config validates"), Config.BuildReferences(Ref, Overrides, Error));
	const auto Id = Link->ID;
	Link->Name = TEXT("RenamedBehavior");
	TestTrue(TEXT("Renaming keeps the contract"), Extension->GetRequirement(*Link) == EStateTreeSlotRequirement::Optional);
	auto* Copy = DuplicateObject<UStateTreeState>(Link, Data->SubTrees[0].Get(),
		MakeUniqueObjectName(Data->SubTrees[0].Get(), UStateTreeState::StaticClass()));
	Copy->ID = FGuid::NewGuid(); Data->SubTrees[0]->Children.Add(Copy); Extension->Validate();
	Copy->Tag = FGameplayTag::RequestGameplayTag(TEXT("AI.Behavior.CombatAction"));
	TestTrue(TEXT("Pasted state retains its policy before assigning a fresh tag"),
		Extension->GetRequirement(*Copy) == EStateTreeSlotRequirement::Optional);
	TestTrue(TEXT("Original state identity remains stable"), Link->ID == Id);
	return true;
}

namespace SlotContractTests
{
	class FDetailsProbe : public IDetailCustomization
	{
	public:
		explicit FDetailsProbe(TSharedPtr<IPropertyHandle>& InHandle) : Handle(InHandle) {}
		virtual void CustomizeDetails(IDetailLayoutBuilder& Builder) override
		{ Handle = Builder.GetProperty(TEXT("StateTreeConfig")); }
	private:
		TSharedPtr<IPropertyHandle>& Handle;
	};
}

namespace SlotContractTests
{
	class FModeRefreshCommand : public IAutomationLatentCommand
	{
	public:
		explicit FModeRefreshCommand(FAutomationTestBase& InTest) : Test(InTest)
		{
			Tree.Reset(Root(nullptr, EStateTreeSlotRequirement::Optional));
			Replacement.Reset(Leaf(TEXT("ModeRefreshLeaf")));
			Nested.Reset(Root(nullptr, EStateTreeSlotRequirement::Optional, nullptr,
				FGameplayTag::RequestGameplayTag(TEXT("AI.Behavior.CombatAction"))));
			Asset.Reset(NewObject<UCharacterAsset>());
			auto* Property = FindFProperty<FStructProperty>(UCharacterAsset::StaticClass(), TEXT("StateTreeConfig"));
			Config = Property->ContainerPtrToValuePtr<FCharacterStateTreeConfig>(Asset.Get()); Config->Root.StateTree = Tree.Get();
			auto& Item = Config->LinkedOverrides.AddDefaulted_GetRef(); Item.StateTag = Tag(); Item.Mode = EStateTreeSlotMode::Inherit;
			auto& Editor = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
			View = Editor.CreateDetailView(FDetailsViewArgs());
			View->RegisterInstancedCustomPropertyLayout(UCharacterAsset::StaticClass(), FOnGetDetailCustomizationInstance::CreateLambda([this]()
			{ return MakeShared<FDetailsProbe>(ConfigHandle); }));
			View->SetObject(Asset.Get());
		}
		virtual bool Update() override
		{
			// Details schedules force refresh on the editor timer manager, so allow real editor frames between edits.
			if (LastFrame == GFrameCounter) { return false; }
			LastFrame = GFrameCounter;
			View->SetRootExpansionStates(true, true);
			View->Tick(FGeometry(), FPlatformTime::Seconds(), 0.01f);
			if (WaitFrames-- > 0) { return false; }
			WaitFrames = 2;
			switch (Step++)
			{
			case 0:
				if (!Test.TestTrue(TEXT("The real Details tree exposes the Mode row"), HasProperty(TEXT("Mode")))) { return true; }
				Test.TestFalse(TEXT("Inherit initially hides the replacement picker"), HasProperty(TEXT("Reference")));
				SetMode(EStateTreeSlotMode::Replace); return false;
			case 1:
				if (!Test.TestTrue(TEXT("Switching Inherit to Replace reveals the asset picker without reopening Details"),
					HasProperty(TEXT("Reference")))) { return true; }
				Test.TestTrue(TEXT("The replacement asset can be assigned"),
					Entry()->GetChildHandle(TEXT("Reference"))->GetChildHandle(TEXT("StateTree"))->SetValue(Replacement.Get())
					== FPropertyAccess::Success);
				return false;
			case 2:
				Test.TestTrue(TEXT("The configuration stores the selected asset"), Config->LinkedOverrides[0].Reference.StateTree.Get() == Replacement.Get());
				Test.TestTrue(TEXT("Assigning a tree refreshes its parameter editor"), HasProperty(TEXT("Value")));
				SetMode(EStateTreeSlotMode::Inherit); return false;
			case 3:
				Test.TestFalse(TEXT("Returning to Inherit removes the replacement picker"), HasProperty(TEXT("Reference")));
				SetMode(EStateTreeSlotMode::Disabled); return false;
			case 4:
				Test.TestFalse(TEXT("Disabled hides the replacement picker"), HasProperty(TEXT("Reference")));
				SetMode(EStateTreeSlotMode::Replace); return false;
			case 5:
				Test.TestTrue(TEXT("Replace reveals the picker again"), HasProperty(TEXT("Reference")));
				Test.TestTrue(TEXT("Mode changes preserve the authored replacement"),
					Config->LinkedOverrides[0].Reference.StateTree.Get() == Replacement.Get());
				Test.TestTrue(TEXT("A replacement subtree can be selected"),
					Entry()->GetChildHandle(TEXT("Reference"))->GetChildHandle(TEXT("StateTree"))->SetValue(Nested.Get())
					== FPropertyAccess::Success);
				return false;
			default:
				Test.TestEqual(TEXT("Selecting a new subtree discovers its nested slot without reopening Details"), Config->LinkedOverrides.Num(), 2);
				return true;
			}
		}
	private:
		TSharedRef<IPropertyHandle> Entry() const
		{ return ConfigHandle->GetChildHandle(TEXT("LinkedOverrides"))->AsArray()->GetElement(0); }
		void SetMode(EStateTreeSlotMode Mode)
		{
			Test.TestTrue(TEXT("The real Details mode edit succeeds"),
				Entry()->GetChildHandle(TEXT("Mode"))->SetValue(static_cast<uint8>(Mode)) == FPropertyAccess::Success);
		}
		bool HasProperty(const TCHAR* Name) const
		{
			return View->GetPropertyRowNumbers().ContainsByPredicate([Name](const auto& Row)
			{ return Row.Value.ToString().EndsWith(Name); });
		}
	private:
		FAutomationTestBase& Test;
		TStrongObjectPtr<UStateTree> Tree, Replacement, Nested;
		TStrongObjectPtr<UCharacterAsset> Asset;
		FCharacterStateTreeConfig* Config = nullptr;
		TSharedPtr<IPropertyHandle> ConfigHandle;
		TSharedPtr<IDetailsView> View;
		uint64 LastFrame = MAX_uint64;
		int32 Step = 0, WaitFrames = 2;
	};
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSlotModeRefreshTest, "IronicRPG.RPGEditor.SlotContracts.ModeRefresh",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSlotModeRefreshTest::RunTest(const FString& Parameters)
{
	FAutomationTestFramework::Get().EnqueueLatentCommand(MakeShared<SlotContractTests::FModeRefreshCommand>(*this));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSlotSaveTest, "IronicRPG.RPGEditor.SlotContracts.Persistence.Save",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSlotSaveTest::RunTest(const FString& Parameters)
{
	using namespace SlotContractTests;
	const FString Path = Mount();
	UPackage* Package = CreatePackage(TEXT("/SlotContractTests/SlotRoot"));
	Package->MarkAsFullyLoaded();
	UStateTree* Tree = Root(nullptr, EStateTreeSlotRequirement::Optional, Package);
	if (!TestNotNull(TEXT("Persistent fixture compiles"), Tree)) { return false; }
	Tree->SetFlags(RF_Public | RF_Standalone);
	FSavePackageArgs Args; Args.TopLevelFlags = RF_Public | RF_Standalone; Args.SaveFlags = SAVE_None;
	return TestTrue(TEXT("Editor and runtime contracts save in the same package"),
		UPackage::SavePackage(Package, Tree, *(Path / TEXT("SlotRoot.uasset")), Args));
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSlotLoadTest, "IronicRPG.RPGEditor.SlotContracts.Persistence.Load",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSlotLoadTest::RunTest(const FString& Parameters)
{
	using namespace SlotContractTests;
	Mount();
	UStateTree* Tree = LoadObject<UStateTree>(nullptr, TEXT("/SlotContractTests/SlotRoot.SlotRoot"));
	if (!TestNotNull(TEXT("The disk fixture loads in a fresh process"), Tree)) { return false; }
	auto* Compiled = Tree->GetExtension<UStateTreeSlotContracts>();
	if (!TestNotNull(TEXT("Runtime extension is serialized"), Compiled)) { return false; }
	TestTrue(TEXT("The runtime optional contract survives package serialization"),
		Compiled->Slots.Num() == 1 && Compiled->Slots[0].Requirement == EStateTreeSlotRequirement::Optional);
	FCharacterStateTreeConfig Config; Config.Root.StateTree = Tree;
	FStateTreeReference Ref; FStateTreeReferenceOverrides Overrides; FString Error;
	TestTrue(TEXT("Cold loaded config validates without a replacement"), Config.BuildReferences(Ref, Overrides, Error));
	Active(*this, *Tree, Overrides, TEXT("Fallback"));
	return true;
}
#endif
