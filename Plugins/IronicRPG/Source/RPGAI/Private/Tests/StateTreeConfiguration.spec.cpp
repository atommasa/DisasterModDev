// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Tests/StateTreeAITestTypes.h"
#include "Tests/StateTreeConfigTestTypes.h"
#include "Characters/CharacterStateTreeConfig.h"
#include "Components/StateTreeAIComponent.h"
#include "Components/StateTreeAIComponentSchema.h"
#include "StateTree.h"
#include "StateTreeCompiler.h"
#include "StateTreeCompilerLog.h"
#include "StateTreeEditorData.h"
#include "StateTreeExecutionContext.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "UObject/UObjectHash.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "HAL/FileManager.h"

namespace
{
	FGameplayTag ConfigSlot() { return FGameplayTag::RequestGameplayTag(TEXT("AI.StateTree.CombatChanged")); }
	UStateTree* MakeConfigTree(FAutomationTestBase& Test, FName Name, float Default, UStateTree* Child = nullptr, UObject* Outer = nullptr)
	{
		UStateTree* Tree = NewObject<UStateTree>(Outer ? Outer : GetTransientPackage(), Name);
		UStateTreeEditorData* Editor = NewObject<UStateTreeEditorData>(Tree);
		Tree->EditorData = Editor;
		Editor->Schema = NewObject<UStateTreeAIComponentSchema>(Editor);
		auto* BagProperty = FindFProperty<FStructProperty>(UStateTreeEditorData::StaticClass(), TEXT("RootParameterPropertyBag"));
		FInstancedPropertyBag& Bag = *BagProperty->ContainerPtrToValuePtr<FInstancedPropertyBag>(Editor);
		Bag.AddProperty(TEXT("Value"), EPropertyBagPropertyType::Float);
		Bag.SetValueFloat(TEXT("Value"), Default);
		UStateTreeState& Root = Editor->AddSubTree(Name);
		auto& Task = Root.AddTask<FStateTreeConfigProbeTask>();
		Editor->AddPropertyBinding(FPropertyBindingPath(Editor->GetRootParametersGuid(), TEXT("Value")), FPropertyBindingPath(Task.ID, TEXT("Value")));
		if (Child)
		{
			UStateTreeState& Link = Root.AddChildState(TEXT("Behavior"), EStateTreeStateType::LinkedAsset);
			Link.Tag = ConfigSlot();
			Link.SetLinkedStateAsset(Child);
			Root.AddTransition(EStateTreeTransitionTrigger::OnEvent,
				FGameplayTag::RequestGameplayTag(TEXT("AI.StateTree.PerceptionChanged")), EStateTreeTransitionType::Succeeded);
		}
		FStateTreeCompilerLog Log;
		FStateTreeCompiler Compiler(Log);
		return Test.TestTrue(TEXT("Configuration fixture compiles"), Compiler.Compile(*Tree)) ? Tree : nullptr;
	}
	FRPGStateTreeReference Reference(UStateTree* Tree, float Value)
	{
		FRPGStateTreeReference Result;
		Result.StateTree = Tree;
		TArray<FString> Changes;
		Result.SyncParameters(*Tree, Changes);
		const FGuid Id = Result.Parameters.FindPropertyDescByName(TEXT("Value"))->ID;
		Result.SetPropertyOverridden(Id, true);
		Result.Parameters.SetValueFloat(TEXT("Value"), Value);
		return Result;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStateTreeConfigurationParameters, "IronicRPG.RPGAI.StateTree.Configuration.Parameters",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStateTreeConfigurationParameters::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UStateTree> Tree(MakeConfigTree(*this, TEXT("ConfigParameters"), 10));
	if (!Tree.IsValid()) { return false; }
	FRPGStateTreeReference Config = Reference(Tree.Get(), 42);
	FStateTreeReference Runtime;
	FString Error;
	TestTrue(TEXT("A valid override produces a reference"), Config.BuildReference(Runtime, Error));
	TestEqual(TEXT("The runtime reference receives the definition override"), Runtime.GetParameters().GetValueFloat(TEXT("Value")).GetValue(), 42.0f);
	TestEqual(TEXT("Shared tree defaults remain unchanged"), Tree->GetDefaultParameters().GetValueFloat(TEXT("Value")).GetValue(), 10.0f);
	Runtime.GetMutableParameters().SetValueFloat(TEXT("Value"), 123);
	TestEqual(TEXT("Runtime changes do not modify the definition"), Config.Parameters.GetValueFloat(TEXT("Value")).GetValue(), 42.0f);
	Config.SetPropertyOverridden(Config.PropertyOverrides[0], false);
	Config.BuildReference(Runtime, Error);
	TestEqual(TEXT("Disabling the override inherits the current default"), Runtime.GetParameters().GetValueFloat(TEXT("Value")).GetValue(), 10.0f);
	Config = Reference(Tree.Get(), 42);
	const FGuid Id = Config.PropertyOverrides[0];
	Config.Parameters.AddProperty(TEXT("Value"), EPropertyBagPropertyType::Int32);
	TestFalse(TEXT("Changed parameter type is rejected before runtime"), Config.BuildReference(Runtime, Error));
	TestTrue(TEXT("Type mismatch provides actionable text"), Error.Contains(TEXT("incompatible")));
	TArray<FString> Changes;
	Config.SyncParameters(*Tree, Changes);
	TestFalse(TEXT("Editor synchronization reports dropped overrides"), Changes.IsEmpty());
	TestFalse(TEXT("Changed type no longer retains the override flag"), Config.PropertyOverrides.Contains(Id));
	Config.PropertyOverrides.Add(FGuid::NewGuid());
	TestFalse(TEXT("Deleted parameter IDs do not silently copy by name"), Config.BuildReference(Runtime, Error));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStateTreeConfigurationEmptySlot, "IronicRPG.RPGAI.StateTree.Configuration.EmptyLinkedSlot",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStateTreeConfigurationEmptySlot::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UStateTree> Child(MakeConfigTree(*this, TEXT("SlotChild"), 20));
	if (!Child.IsValid()) { return false; }
	TStrongObjectPtr<UStateTree> Root(MakeConfigTree(*this, TEXT("SlotRoot"), 10, Child.Get()));
	if (!Root.IsValid()) { return false; }
	auto* Editor = CastChecked<UStateTreeEditorData>(Root->EditorData);
	UStateTreeState* Link = Editor->SubTrees[0]->Children[0];
	Link->SetLinkedStateAsset(nullptr);
	FStateTreeCompilerLog Log;
	FStateTreeCompiler Compiler(Log);
	if (!TestTrue(TEXT("A tagged slot without a default asset compiles"), Compiler.Compile(*Root))) { return false; }
	FCharacterStateTreeConfig Config;
	Config.Root.StateTree = Root.Get();
	FRPGLinkedStateTreeOverride& Item = Config.LinkedOverrides.AddDefaulted_GetRef();
	Item.StateTag = ConfigSlot();
	Item.Reference = Reference(Child.Get(), 75);
	FStateTreeReference RootReference;
	FStateTreeReferenceOverrides Overrides;
	FString Error;
	TestTrue(TEXT("A character override fills an empty core slot"), Config.BuildReferences(RootReference, Overrides, Error));
	Config.LinkedOverrides.Reset();
	TestFalse(TEXT("An unfilled slot is rejected even though the root is compiled"), Config.BuildReferences(RootReference, Overrides, Error));
	TestTrue(TEXT("The error identifies the owning tree"), Error.Contains(Root->GetPathName()));
	TestTrue(TEXT("The error identifies the complete state path"), Error.Contains(TEXT("SlotRoot/Behavior")));
	TestTrue(TEXT("The error identifies the slot tag"), Error.Contains(ConfigSlot().ToString()));
	TestTrue(TEXT("The error explains how to supply the missing asset"), Error.Contains(TEXT("matching character override")));
	Link->Tag = FGameplayTag();
	FStateTreeCompilerLog UntaggedLog;
	FStateTreeCompiler UntaggedCompiler(UntaggedLog);
	if (!TestTrue(TEXT("An untagged empty slot can also compile in the engine"), UntaggedCompiler.Compile(*Root))) { return false; }
	TestFalse(TEXT("An untagged empty slot cannot resolve a child"), Config.BuildReferences(RootReference, Overrides, Error));
	TestTrue(TEXT("The untagged slot error explains how to create an override slot"), Error.Contains(TEXT("assign a State Tag")));
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStateTreeConfigurationHierarchy, "IronicRPG.RPGAI.StateTree.Configuration.LinkedHierarchy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStateTreeConfigurationHierarchy::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UStateTree> Default(MakeConfigTree(*this, TEXT("DefaultBehavior"), 20));
	TStrongObjectPtr<UStateTree> Replacement(MakeConfigTree(*this, TEXT("CustomBehavior"), 30));
	if (!Default.IsValid() || !Replacement.IsValid()) { return false; }
	TStrongObjectPtr<UStateTree> Root(MakeConfigTree(*this, TEXT("ConfigRoot"), 10, Default.Get()));
	if (!Root.IsValid()) { return false; }
	FCharacterStateTreeConfig Config;
	Config.Root = Reference(Root.Get(), 100);
	FRPGLinkedStateTreeOverride& Item = Config.LinkedOverrides.AddDefaulted_GetRef();
	Item.StateTag = ConfigSlot();
	Item.Reference = Reference(Replacement.Get(), 200);
	FStateTreeReference RootRef;
	FStateTreeReferenceOverrides Overrides;
	FString Error;
	if (!TestTrue(TEXT("The root and linked overrides validate"), Config.BuildReferences(RootRef, Overrides, Error))) { AddError(Error); return false; }
	TStrongObjectPtr<UGameInstance> Game(NewObject<UGameInstance>(GEngine));
	Game->InitializeStandalone(FName(*FGuid::NewGuid().ToString()));
	UWorld* World = Game->GetWorld();
	auto* Controller = World->SpawnActor<AAIController>();
	auto* Pawn = World->SpawnActor<APawn>();
	FStateTreeInstanceData Instance;
	FStateTreeExecutionContext Context(*Controller, *Root, Instance);
	Context.SetContextDataByName(TEXT("AIController"), FStateTreeDataView(Controller));
	Context.SetContextDataByName(TEXT("Actor"), FStateTreeDataView(Pawn));
	Context.SetLinkedStateTreeOverrides(Overrides);
	TestEqual(TEXT("Root and replacement execute in one tree instance"), Context.Start(RootRef.GetGlobalParameters()), EStateTreeRunStatus::Running);
	TestTrue(TEXT("The replacement rather than the default child is selected"), Context.GetActiveStateNames().Contains(TEXT("CustomBehavior")));
	TArray<float> Values;
	for (int32 Index = 0; Index < Instance.Num(); ++Index)
	{
		if (!Instance.IsObject(Index) && Instance.GetStruct(Index).GetScriptStruct() == FStateTreeConfigProbeData::StaticStruct())
		{
			Values.Add(Instance.GetStruct(Index).Get<FStateTreeConfigProbeData>().Value);
		}
	}
	TestTrue(TEXT("Root and child bindings receive their independent parameter values"), Values.Contains(100) && Values.Contains(200));
	Context.SendEvent(FGameplayTag::RequestGameplayTag(TEXT("AI.StateTree.PerceptionChanged")));
	TestEqual(TEXT("A core transition can interrupt the linked child"), Context.Tick(0.1f), EStateTreeRunStatus::Succeeded);
	Context.Stop();
	const FRPGLinkedStateTreeOverride Duplicate = Config.LinkedOverrides[0];
	Config.LinkedOverrides.Add(Duplicate);
	TestFalse(TEXT("Duplicate slot tags are rejected"), Config.BuildReferences(RootRef, Overrides, Error));
	Config.LinkedOverrides.Pop();
	Config.LinkedOverrides[0].StateTag = FGameplayTag::RequestGameplayTag(TEXT("AI.StateTree.TagsChanged"));
	TestFalse(TEXT("Unknown slot tags are rejected rather than ignored"), Config.BuildReferences(RootRef, Overrides, Error));
	Config.LinkedOverrides[0].StateTag = ConfigSlot();
	Config.LinkedOverrides[0].Reference.StateTree = Root.Get();
	Config.LinkedOverrides[0].Reference.PropertyOverrides.Reset();
	TestFalse(TEXT("A root-to-itself linked override cannot recurse"), Config.BuildReferences(RootRef, Overrides, Error));
	Config.LinkedOverrides.Reset();
	TestTrue(TEXT("No override uses the core's default linked asset"), Config.BuildReferences(RootRef, Overrides, Error));
	Game->Shutdown();
	return true;
}
namespace
{
	struct FColdStateTreeScenario
	{
		FAutomationTestBase* Test = nullptr;
		TStrongObjectPtr<UGameInstance> Game;
		TStrongObjectPtr<UCharacterAsset> Asset;
		TStrongObjectPtr<UCharacterAsset> OtherAsset;
		ARPGAIController* Controller = nullptr;
		FString MountDirectory;
		double Started = FPlatformTime::Seconds();
		bool bCancelled = false;
		~FColdStateTreeScenario()
		{
			if (Game.IsValid())
			{
				UWorld* World = Game->GetWorld();
				Game->Shutdown();
				World->DestroyWorld(false);
				GEngine->DestroyWorldContext(World);
			}
			FPackageName::UnRegisterMountPoint(TEXT("/RPGStateTreeConfigTests/"), MountDirectory);
		}
	};

	TSharedPtr<FColdStateTreeScenario> PrepareColdScenario(FAutomationTestBase& Test, bool bCancel)
	{
		auto State = MakeShared<FColdStateTreeScenario>();
		State->Test = &Test;
		State->bCancelled = bCancel;
		State->MountDirectory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation/CharacterStateTree")
			/ FGuid::NewGuid().ToString(EGuidFormats::Digits)) + TEXT("/");
		IFileManager::Get().MakeDirectory(*State->MountDirectory, true);
		FPackageName::RegisterMountPoint(TEXT("/RPGStateTreeConfigTests/"), State->MountDirectory);
		const FString PackagePrefix = TEXT("/RPGStateTreeConfigTests/") + FGuid::NewGuid().ToString(EGuidFormats::Digits) + TEXT("/");
		State->Asset.Reset(NewObject<UCharacterAsset>());
		auto* ConfigProperty = FindFProperty<FStructProperty>(UCharacterAsset::StaticClass(), TEXT("StateTreeConfig"));
		FCharacterStateTreeConfig& Config = *ConfigProperty->ContainerPtrToValuePtr<FCharacterStateTreeConfig>(State->Asset.Get());
		{
			UPackage* DefaultPackage = CreatePackage(*(PackagePrefix + TEXT("Default")));
			UPackage* ReplacementPackage = CreatePackage(*(PackagePrefix + TEXT("Replacement")));
			UPackage* RootPackage = CreatePackage(*(PackagePrefix + TEXT("Root")));
			UStateTree* Default = MakeConfigTree(Test, TEXT("ColdDefault"), 20, nullptr, DefaultPackage);
			UStateTree* Replacement = MakeConfigTree(Test, TEXT("ColdReplacement"), 30, nullptr, ReplacementPackage);
			UStateTree* Root = Default ? MakeConfigTree(Test, TEXT("ColdRoot"), 10, Default, RootPackage) : nullptr;
			if (!Default || !Replacement || !Root) { return nullptr; }
			Config.Root = Reference(Root, 100);
			FRPGLinkedStateTreeOverride& Item = Config.LinkedOverrides.AddDefaulted_GetRef();
			Item.StateTag = ConfigSlot();
			Item.Reference = Reference(Replacement, 200);
			for (UStateTree* Tree : { Default, Replacement, Root })
			{
				Tree->SetFlags(RF_Public | RF_Standalone);
				FSavePackageArgs Args;
				Args.TopLevelFlags = RF_Public | RF_Standalone;
				const FString Filename = FPackageName::LongPackageNameToFilename(Tree->GetPackage()->GetName(), FPackageName::GetAssetPackageExtension());
				IFileManager::Get().MakeDirectory(*FPaths::GetPath(Filename), true);
				if (!Test.TestTrue(TEXT("Cold StateTree fixture saves outside production Content"),
					UPackage::SavePackage(Tree->GetPackage(), Tree, *Filename, Args))) { return nullptr; }
				ForEachObjectWithPackage(Tree->GetPackage(), [](UObject* Object) { Object->ClearFlags(RF_Standalone); return true; });
				Tree->GetPackage()->ClearFlags(RF_Standalone);
			}
		}
		CollectGarbage(GARBAGE_COLLECTION_KEEPFLAGS);
		if (!Test.TestNull(TEXT("Root asset is cold before the controller requests it"), Config.Root.StateTree.Get())
			|| !Test.TestNull(TEXT("Override asset is cold before the controller requests it"), Config.LinkedOverrides[0].Reference.StateTree.Get()))
		{
			return nullptr;
		}
		State->Game.Reset(NewObject<UGameInstance>(GEngine));
		State->Game->InitializeStandalone(FName(*FGuid::NewGuid().ToString()));
		UWorld* World = State->Game->GetWorld();
		World->CreateAISystem();
		World->SetGameMode(FURL());
		State->Controller = World->SpawnActor<ARPGAIController>();
		FActorSpawnParameters Spawn;
		Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		auto* Pawn = World->SpawnActor<AStateTreeAITestCharacter>(Spawn);
		Pawn->SetTestAsset(State->Asset.Get());
		Pawn->PrepareForSubsystemSpawn(false);
		Pawn->SetCharacterData(FCharacterSaveData());
		Pawn->CompleteInitialization();
		World->InitializeActorsForPlay(FURL());
		World->BeginPlay();
		State->Controller->Possess(Pawn);
		Test.TestTrue(TEXT("Cold loading returns before the brain starts"),
			State->Controller->StateTreeComponent->GetStateTreeRunStatus() != EStateTreeRunStatus::Running);
		if (bCancel)
		{
			State->OtherAsset.Reset(NewObject<UCharacterAsset>());
			FCharacterStateTreeConfig& OtherConfig = *ConfigProperty->ContainerPtrToValuePtr<FCharacterStateTreeConfig>(State->OtherAsset.Get());
			OtherConfig.Root = Reference(MakeConfigTree(Test, TEXT("NewCharacterBehavior"), 77), 88);
			auto* Other = World->SpawnActor<AStateTreeAITestCharacter>(Spawn);
			Other->SetTestAsset(State->OtherAsset.Get());
			Other->PrepareForSubsystemSpawn(false);
			Other->SetCharacterData(FCharacterSaveData());
			Other->CompleteInitialization();
			State->Controller->UnPossess();
			State->Controller->Possess(Other);
		}
		State->Started = FPlatformTime::Seconds();
		return State;
	}

	class FWaitForColdStateTree : public IAutomationLatentCommand
	{
	public:
		explicit FWaitForColdStateTree(TSharedRef<FColdStateTreeScenario> InState) : State(InState) {}
		virtual bool Update() override
		{
			State->Game->GetWorld()->Tick(LEVELTICK_TimeOnly, 0.01f);
			UStateTreeAIComponent* Brain = State->Controller->StateTreeComponent;
			if (State->bCancelled)
			{
				if (FPlatformTime::Seconds() - State->Started < 0.5) { return false; }
				State->Test->TestTrue(TEXT("Late completion cannot restore the previous character's behavior"),
					Brain->GetActiveStateNames().Contains(TEXT("NewCharacterBehavior")));
				const auto* OverridesProperty = FindFProperty<FStructProperty>(UStateTreeComponent::StaticClass(), TEXT("LinkedStateTreeOverrides"));
				State->Test->TestTrue(TEXT("Control handoff clears the old linked override table"),
					OverridesProperty->ContainerPtrToValuePtr<FStateTreeReferenceOverrides>(Brain)->GetOverrideItems().IsEmpty());
				return true;
			}
			if (Brain->GetStateTreeRunStatus() != EStateTreeRunStatus::Running)
			{
				if (FPlatformTime::Seconds() - State->Started < 10.0) { return false; }
				State->Test->AddError(TEXT("Asynchronously loaded StateTree configuration never started."));
				return true;
			}
			State->Test->TestTrue(TEXT("Cold linked asset is selected after asynchronous load"), Brain->GetActiveStateNames().Contains(TEXT("ColdReplacement")));
			const auto* RefProperty = FindFProperty<FStructProperty>(UStateTreeComponent::StaticClass(), TEXT("StateTreeRef"));
			const FStateTreeReference& Ref = *RefProperty->ContainerPtrToValuePtr<FStateTreeReference>(Brain);
			State->Test->TestEqual(TEXT("The controller preserves configured root parameters after loading"),
				Ref.GetParameters().GetValueFloat(TEXT("Value")).GetValue(), 100.0f);
			return true;
		}
	private:
		TSharedRef<FColdStateTreeScenario> State;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStateTreeConfigurationAsync, "IronicRPG.RPGAI.StateTree.Configuration.AsyncLoad",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStateTreeConfigurationAsync::RunTest(const FString& Parameters)
{
	TSharedPtr<FColdStateTreeScenario> State = PrepareColdScenario(*this, false);
	if (!State) { return false; }
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForColdStateTree(State.ToSharedRef()));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStateTreeConfigurationCancellation, "IronicRPG.RPGAI.StateTree.Configuration.CancelOnControlHandoff",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStateTreeConfigurationCancellation::RunTest(const FString& Parameters)
{
	TSharedPtr<FColdStateTreeScenario> State = PrepareColdScenario(*this, true);
	if (!State) { return false; }
	ADD_LATENT_AUTOMATION_COMMAND(FWaitForColdStateTree(State.ToSharedRef()));
	return true;
}
#endif
