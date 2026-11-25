// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "StateTree/StateTreePlayAnimationTask.h"
#include "Characters/BaseCharacter.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "AIController.h"
#include "Components/StateTreeAIComponentSchema.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "NativeGameplayTags.h"
#include "StateTree.h"
#include "StateTreeCompiler.h"
#include "StateTreeCompilerLog.h"
#include "StateTreeEditorData.h"
#include "StateTreeExecutionContext.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"
#include "HAL/FileManager.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"

namespace StateTreeAnimationTaskTests
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(AnimationTag, "Test.StateTree.PlayAnimation");

	UStateTree* MakeTree(FAutomationTestBase& Test, FGameplayTag Tag)
	{
		UStateTree* Tree = NewObject<UStateTree>();
		auto* Editor = NewObject<UStateTreeEditorData>(Tree);
		Tree->EditorData = Editor;
		Editor->Schema = NewObject<UStateTreeAIComponentSchema>(Editor);
		UStateTreeState& Root = Editor->AddSubTree(TEXT("Animation"));
		auto& Task = Root.AddTask<FStateTreePlayAnimationTask>();
		Task.GetInstanceData().AnimationTag = Tag;
		for (const FStateTreeExternalDataDesc& Desc : Editor->Schema->GetContextDataDescs())
		{
			if (Desc.Name == TEXT("Actor"))
			{
				Editor->AddPropertyBinding(FPropertyBindingPath(Desc.ID), FPropertyBindingPath(Task.ID, TEXT("Actor")));
			}
		}
		Root.AddTransition(EStateTreeTransitionTrigger::OnStateSucceeded, EStateTreeTransitionType::Succeeded);
		Root.AddTransition(EStateTreeTransitionTrigger::OnStateFailed, EStateTreeTransitionType::Failed);
		FStateTreeCompilerLog Log;
		FStateTreeCompiler Compiler(Log);
		if (!Test.TestTrue(TEXT("Animation task compiles with Actor context binding"), Compiler.Compile(*Tree)))
		{
			Log.DumpToLog(LogTemp);
			return nullptr;
		}
		return Tree;
	}

	EStateTreeRunStatus RunTask(FAutomationTestBase& Test, AAIController& Controller, AActor& Actor, FGameplayTag Tag)
	{
		TStrongObjectPtr<UStateTree> Tree(MakeTree(Test, Tag));
		if (!Tree) { return EStateTreeRunStatus::Unset; }
		FStateTreeInstanceData Instance;
		FStateTreeExecutionContext Context(Controller, *Tree, Instance);
		Context.SetContextDataByName(TEXT("AIController"), FStateTreeDataView(&Controller));
		Context.SetContextDataByName(TEXT("Actor"), FStateTreeDataView(&Actor));
		const EStateTreeRunStatus Start = Context.Start();
		const EStateTreeRunStatus Result = Start == EStateTreeRunStatus::Running ? Context.Tick(0.f) : Start;
		Context.Stop();
		return Result;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStateTreeAnimationTaskRequest, "IronicRPG.RPGAI.StateTree.PlayAnimation.Request",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStateTreeAnimationTaskRequest::RunTest(const FString& Parameters)
{
	using namespace StateTreeAnimationTaskTests;
	const auto Values = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(true)
		.CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).CreateFXSystem(false);
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
	GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
	ABaseCharacter* Character = World->SpawnActor<ABaseCharacter>();
	AAIController* Controller = World->SpawnActor<AAIController>();
	Controller->Possess(Character);
	Character->GetMesh()->SetSkeletalMeshAsset(LoadObject<USkeletalMesh>(nullptr,
		TEXT("/Game/Characters/Mannequins/Meshes/SKM_Quinn.SKM_Quinn")));
	Character->GetMesh()->SetAnimInstanceClass(UAnimInstance::StaticClass());
	UAnimMontage* Montage = LoadObject<UAnimMontage>(nullptr, TEXT("/Game/Characters/Mannequins/Animations/Quinn/AM_Waiting.AM_Waiting"));

	// Author a transient fallback through reflection to keep Chooser ownership and linkage inside RPGCore.
	// RPGCore.Animation separately verifies tag filtering and output parameters using the native Chooser API.
	UClass* TableClass = LoadClass<UObject>(nullptr, TEXT("/Script/Chooser.ChooserTable"));
	UObject* Table = NewObject<UObject>(Character, TableClass);
	FindFProperty<FClassProperty>(TableClass, TEXT("OutputObjectType"))->SetObjectPropertyValue_InContainer(Table, UAnimMontage::StaticClass());
	auto* Fallback = FindFProperty<FStructProperty>(TableClass, TEXT("FallbackResult"))->ContainerPtrToValuePtr<FInstancedStruct>(Table);
	UScriptStruct* ResultType = FindObjectChecked<UScriptStruct>(nullptr, TEXT("/Script/Chooser.SoftAssetChooser"));
	Fallback->InitializeAs(ResultType);
	FindFProperty<FSoftObjectProperty>(ResultType, TEXT("Asset"))->SetPropertyValue_InContainer(Fallback->GetMutableMemory(), FSoftObjectPtr(Montage));
	UCharacterAsset* Asset = NewObject<UCharacterAsset>(Character);
	FindFProperty<FSoftObjectProperty>(UCharacterAsset::StaticClass(), TEXT("AnimationTable"))
		->SetPropertyValue_InContainer(Asset, FSoftObjectPtr(Table));
	FindFProperty<FObjectPropertyBase>(ABaseCharacter::StaticClass(), TEXT("CharacterAsset"))->SetObjectPropertyValue_InContainer(Character, Asset);

	TestEqual(TEXT("The task immediately succeeds when playback starts"),
		RunTask(*this, *Controller, *Character, AnimationTag), EStateTreeRunStatus::Succeeded);
	UAnimInstance* Anim = Character->GetMesh()->GetAnimInstance();
	if (TestNotNull(TEXT("Animation instance exists"), Anim))
	{
		TestTrue(TEXT("Task exit leaves the CT-selected montage playing"), Anim->Montage_IsPlaying(Montage));
	}
	TestEqual(TEXT("Empty tags fail the task"), RunTask(*this, *Controller, *Character, FGameplayTag()), EStateTreeRunStatus::Failed);
	APawn* NonCharacter = World->SpawnActor<APawn>();
	TestEqual(TEXT("Non-character Actors fail the task"), RunTask(*this, *Controller, *NonCharacter, AnimationTag), EStateTreeRunStatus::Failed);
	FindFProperty<FObjectPropertyBase>(ABaseCharacter::StaticClass(), TEXT("CharacterAsset"))->SetObjectPropertyValue_InContainer(Character, nullptr);
	TestEqual(TEXT("Missing character CT fails the task"), RunTask(*this, *Controller, *Character, AnimationTag), EStateTreeRunStatus::Failed);
	World->DestroyWorld(false);
	GEngine->DestroyWorldContext(World);
	return true;
}

namespace StateTreeAnimationTaskTests
{
	struct FAsyncState
	{
		UWorld* World = nullptr;
		ABaseCharacter* Character = nullptr;
		TStrongObjectPtr<UStateTree> Tree;
		TStrongObjectPtr<UObject> Table;
		FStateTreeInstanceData Instance;
		TUniquePtr<FStateTreeExecutionContext> Context;
		FString MountRoot;
		FString Directory;
		FString Filename;
		FSoftObjectPath MontagePath;
		double Deadline = FPlatformTime::Seconds() + 20.0;
		int32 Frames = 0;
		bool bExitWhileLoading = false;

		~FAsyncState()
		{
			if (Context) { Context->Stop(); }
			Context.Reset();
			if (World) { World->DestroyWorld(false); GEngine->DestroyWorldContext(World); }
			FlushAsyncLoading();
			if (UPackage* Package = FindPackage(nullptr, *MontagePath.GetLongPackageName())) { ResetLoaders(Package); }
			FPackageName::UnRegisterMountPoint(MountRoot, Directory);
			IFileManager::Get().Delete(*Filename);
			IFileManager::Get().DeleteDirectory(*Directory, false, false);
		}
	};
}

DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FCheckStateTreeAnimMontageLoad,
	TSharedPtr<StateTreeAnimationTaskTests::FAsyncState>, State, FAutomationTestBase*, Test);
bool FCheckStateTreeAnimMontageLoad::Update()
{
	if (FPlatformTime::Seconds() > State->Deadline) { Test->AddError(TEXT("StateTree montage load timed out")); return true; }
	++State->Frames;
	UAnimInstance* Anim = State->Character->GetMesh()->GetAnimInstance();
	UAnimMontage* Montage = Cast<UAnimMontage>(State->MontagePath.ResolveObject());
	if (State->bExitWhileLoading)
	{
		if (State->Frames < 12) { return false; }
		Test->TestFalse(TEXT("Leaving the state while loading never starts the montage later"), Montage && Anim->Montage_IsPlaying(Montage));
		return true;
	}
	const auto Status = State->Context->Tick(0.f);
	if (Status == EStateTreeRunStatus::Running) { return false; }
	Test->TestEqual(TEXT("StateTree succeeds only after async playback starts"), Status, EStateTreeRunStatus::Succeeded);
	Test->TestTrue(TEXT("Async montage is still playing after successful task exit"), Montage && Anim->Montage_IsPlaying(Montage));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStateTreeAnimMontageAsyncTest, "IronicRPG.RPGAI.StateTree.PlayAnimation.AsyncLoad",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStateTreeAnimMontageAsyncTest::RunTest(const FString& Parameters)
{
	using namespace StateTreeAnimationTaskTests;
	for (const bool bExit : { false, true })
	{
		const auto S = MakeShared<FAsyncState>();
		S->bExitWhileLoading = bExit;
		const auto Values = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(true)
			.CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).CreateFXSystem(false);
		S->World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
		GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(S->World);
		S->Character = S->World->SpawnActor<ABaseCharacter>();
		AAIController* Controller = S->World->SpawnActor<AAIController>();
		Controller->Possess(S->Character);
		S->Character->GetMesh()->SetSkeletalMeshAsset(LoadObject<USkeletalMesh>(nullptr,
			TEXT("/Game/Characters/Mannequins/Meshes/SKM_Quinn.SKM_Quinn")));
		S->Character->GetMesh()->SetAnimInstanceClass(UAnimInstance::StaticClass());
		UAnimMontage* Source = LoadObject<UAnimMontage>(nullptr, TEXT("/Game/Characters/Mannequins/Animations/Quinn/AM_Waiting.AM_Waiting"));
		const FString Id = FGuid::NewGuid().ToString(EGuidFormats::Digits);
		S->MountRoot = TEXT("/RPGStateTreeMontageTest") + Id + TEXT("/");
		S->Directory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation/StateTreeMontage") / Id) + TEXT("/");
		IFileManager::Get().MakeDirectory(*S->Directory, true);
		FPackageName::RegisterMountPoint(S->MountRoot, S->Directory);
		UPackage* Package = CreatePackage(*(S->MountRoot + TEXT("Cold")));
		UAnimMontage* Cold = DuplicateObject<UAnimMontage>(Source, Package, TEXT("Cold"));
		Cold->SetFlags(RF_Public | RF_Standalone);
		S->Filename = S->Directory + TEXT("Cold.uasset");
		FSavePackageArgs Args;
		Args.TopLevelFlags = RF_Public | RF_Standalone;
		Args.SaveFlags = SAVE_NoError;
		if (!TestTrue(TEXT("Temporary montage is saved"), UPackage::SavePackage(Package, Cold, *S->Filename, Args))) { return false; }
		S->MontagePath = FSoftObjectPath(Cold);
		Cold->ClearFlags(RF_Standalone);
		Package->SetDirtyFlag(false);

		UClass* TableClass = LoadClass<UObject>(nullptr, TEXT("/Script/Chooser.ChooserTable"));
		S->Table.Reset(NewObject<UObject>(S->Character, TableClass));
		FindFProperty<FClassProperty>(TableClass, TEXT("OutputObjectType"))
			->SetObjectPropertyValue_InContainer(S->Table.Get(), UAnimMontage::StaticClass());
		auto* Fallback = FindFProperty<FStructProperty>(TableClass, TEXT("FallbackResult"))->ContainerPtrToValuePtr<FInstancedStruct>(S->Table.Get());
		UScriptStruct* ResultType = FindObjectChecked<UScriptStruct>(nullptr, TEXT("/Script/Chooser.SoftAssetChooser"));
		Fallback->InitializeAs(ResultType);
		FindFProperty<FSoftObjectProperty>(ResultType, TEXT("Asset"))
			->SetPropertyValue_InContainer(Fallback->GetMutableMemory(), FSoftObjectPtr(S->MontagePath));
		UCharacterAsset* Asset = NewObject<UCharacterAsset>(S->Character);
		FindFProperty<FSoftObjectProperty>(UCharacterAsset::StaticClass(), TEXT("AnimationTable"))
			->SetPropertyValue_InContainer(Asset, FSoftObjectPtr(S->Table.Get()));
		FindFProperty<FObjectPropertyBase>(ABaseCharacter::StaticClass(), TEXT("CharacterAsset"))->SetObjectPropertyValue_InContainer(S->Character, Asset);
		// Earlier cases may still be loading; settle them before forcing package collection.
		FlushAsyncLoading();
		CollectGarbage(RF_NoFlags);
		if (!TestNull(TEXT("StateTree test starts with a genuinely unloaded montage"), S->MontagePath.ResolveObject())) { return false; }
		S->Tree.Reset(MakeTree(*this, AnimationTag));
		if (!S->Tree) { return false; }
		S->Context = MakeUnique<FStateTreeExecutionContext>(*Controller, *S->Tree, S->Instance);
		S->Context->SetContextDataByName(TEXT("AIController"), FStateTreeDataView(Controller));
		S->Context->SetContextDataByName(TEXT("Actor"), FStateTreeDataView(S->Character));
		TestEqual(TEXT("StateTree waits while the montage is loading"), S->Context->Start(), EStateTreeRunStatus::Running);
		if (bExit) { S->Context->Stop(); }
		ADD_LATENT_AUTOMATION_COMMAND(FCheckStateTreeAnimMontageLoad(S, this));
	}
	return true;
}
#endif
