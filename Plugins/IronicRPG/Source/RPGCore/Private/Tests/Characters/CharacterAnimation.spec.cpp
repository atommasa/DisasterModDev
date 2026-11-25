// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Characters/BaseCharacter.h"
#include "Tests/Characters/CharacterStandbyTestTypes.h"
#include "Characters/Components/CharacterAbilitySystemComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Chooser.h"
#include "GameplayTagColumn.h"
#include "FloatRangeColumn.h"
#include "OutputFloatColumn.h"
#include "ObjectChooser_Asset.h"
#include "AIController.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "NativeGameplayTags.h"
#include "UObject/UnrealType.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "HAL/FileManager.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"
#include "UObject/SavePackage.h"
#include "UObject/StrongObjectPtr.h"

namespace CharacterAnimationTests
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(FirstTag, "Test.StateTree.Animation.First");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(SecondTag, "Test.StateTree.Animation.Second");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(MissingTag, "Test.StateTree.Animation.Missing");

	struct FFixture
	{
		UWorld* World;
		ABaseCharacter* Character;
		AAIController* Controller;
		UChooserTable* Table;
		UAnimMontage* First;
		UAnimMontage* Second;
		TStrongObjectPtr<UChooserTable> TableRoot;
		TStrongObjectPtr<UAnimMontage> FirstRoot;
		TStrongObjectPtr<UAnimMontage> SecondRoot;

		FFixture()
		{
			const auto Values = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(true)
				.CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).CreateFXSystem(false);
			World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
			GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
			Character = World->SpawnActor<ABaseCharacter>();
			Controller = World->SpawnActor<AAIController>();
			Controller->Possess(Character);
			Character->GetMesh()->SetSkeletalMeshAsset(LoadObject<USkeletalMesh>(nullptr,
				TEXT("/Game/Characters/Mannequins/Meshes/SKM_Quinn.SKM_Quinn")));
			Character->GetMesh()->SetAnimInstanceClass(UAnimInstance::StaticClass());
			First = LoadObject<UAnimMontage>(nullptr, TEXT("/Game/Characters/Mannequins/Animations/Quinn/AM_Waiting.AM_Waiting"));
			Second = LoadObject<UAnimMontage>(nullptr, TEXT("/Game/Characters/Mannequins/Animations/Quinn/AM_Stretching.AM_Stretching"));
			FirstRoot.Reset(First);
			SecondRoot.Reset(Second);

			Table = NewObject<UChooserTable>(Character);
			TableRoot.Reset(Table);
			Table->OutputObjectType = UAnimMontage::StaticClass();
			FContextObjectTypeStruct InputType;
			InputType.Struct = FCharacterAnimInput::StaticStruct();
			Table->ContextData.Add(FInstancedStruct::Make(InputType));
			FContextObjectTypeStruct OutputType;
			OutputType.Struct = FindObjectChecked<UScriptStruct>(nullptr, TEXT("/Script/RPGCore.CharacterAnimEntry"));
			OutputType.Direction = EContextObjectDirection::Write;
			Table->ContextData.Add(FInstancedStruct::Make(OutputType));

			FGameplayTagColumn Tags;
			Tags.bMatchExact = true;
			auto& TagBinding = Tags.InputValue.GetMutable<FGameplayTagContextProperty>().Binding;
			TagBinding.PropertyBindingChain = {TEXT("AnimTagContainer")};
			Tags.RowValues = {FGameplayTagContainer(FirstTag), FGameplayTagContainer(SecondTag)};
			Table->ColumnsStructs.Add(FInstancedStruct::Make(Tags));
			for (UAnimMontage* Montage : {First, Second})
			{
				FSoftAssetChooser Result;
				Result.Asset = Montage;
				Table->ResultsStructs.Add(FInstancedStruct::Make(Result));
			}
			AddFloatOutput(TEXT("PlayRate"), 0.75, 1.25);
			AddFloatOutput(TEXT("StartTimeSeconds"), 0.1, 0.2);
			Table->Compile(true);

			UCharacterAsset* Asset = NewObject<UCharacterAsset>(Character);
			auto* TableProperty = FindFProperty<FSoftObjectProperty>(UCharacterAsset::StaticClass(), TEXT("AnimationTable"));
			*TableProperty->ContainerPtrToValuePtr<TSoftObjectPtr<UChooserTable>>(Asset) = Table;
			FindFProperty<FObjectPropertyBase>(ABaseCharacter::StaticClass(), TEXT("CharacterAsset"))->SetObjectPropertyValue_InContainer(Character, Asset);
		}
		~FFixture() { World->DestroyWorld(false); GEngine->DestroyWorldContext(World); }

		void AddFloatOutput(FName Property, double FirstValue, double SecondValue)
		{
			FOutputFloatColumn Output;
			auto& Binding = Output.InputValue.GetMutable<FFloatContextProperty>().Binding;
			Binding.ContextIndex = 1;
			Binding.PropertyBindingChain = {Property};
			Output.RowValues = {FirstValue, SecondValue};
			Table->ColumnsStructs.Add(FInstancedStruct::Make(Output));
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharacterAnimationChooser, "IronicRPG.RPGCore.Animation.ChooserPlayback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharacterAnimationChooser::RunTest(const FString& Parameters)
{
	using namespace CharacterAnimationTests;
	FFixture Fixture;
	UAnimInstance* Anim = Fixture.Character->GetMesh()->GetAnimInstance();
	if (!TestNotNull(TEXT("Animation instance exists"), Anim) || !TestNotNull(TEXT("First montage loads"), Fixture.First)
		|| !TestNotNull(TEXT("Second montage loads"), Fixture.Second)) { return false; }
	TestEqual(TEXT("Request starts the chooser-selected montage"),
		Fixture.Character->RequestPlayAnimMontage(FirstTag), true);
	TestTrue(TEXT("Selected montage is playing"), Anim->Montage_IsPlaying(Fixture.First));
	TestEqual(TEXT("Chooser play rate is used"), Anim->Montage_GetPlayRate(Fixture.First), 0.75f);
	TestEqual(TEXT("Chooser start time is used"), Anim->Montage_GetPosition(Fixture.First), 0.1f);
	TestEqual(TEXT("A different tag selects the second montage"),
		Fixture.Character->RequestPlayAnimMontage(SecondTag), true);
	TestTrue(TEXT("Second selection is playing"), Anim->Montage_IsPlaying(Fixture.Second));
	TestFalse(TEXT("The first version permits interruption of the previous montage"), Anim->Montage_IsPlaying(Fixture.First));
	TestEqual(TEXT("The second row controls play rate"), Anim->Montage_GetPlayRate(Fixture.Second), 1.25f);
	TestEqual(TEXT("The second row controls start time"), Anim->Montage_GetPosition(Fixture.Second), 0.2f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharacterAnimationFailure, "IronicRPG.RPGCore.Animation.RejectedRequests",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharacterAnimationFailure::RunTest(const FString& Parameters)
{
	using namespace CharacterAnimationTests;
	FFixture Fixture;
	TestTrue(TEXT("Baseline request starts"), Fixture.Character->RequestPlayAnimMontage(FirstTag));
	TestEqual(TEXT("No matching chooser row rejects playback"),
		Fixture.Character->RequestPlayAnimMontage(MissingTag), false);
	TestEqual(TEXT("An empty tag rejects playback"), Fixture.Character->RequestPlayAnimMontage(FGameplayTag()), false);

	TestTrue(TEXT("Rejected requests leave the active montage alone"),
		Fixture.Character->GetMesh()->GetAnimInstance()->Montage_IsPlaying(Fixture.First));
	Fixture.Table->ColumnsStructs[1].GetMutable<FOutputFloatColumn>().RowValues[0] = 0;
	TestFalse(TEXT("A zero chooser play rate is rejected"), Fixture.Character->RequestPlayAnimMontage(FirstTag));
	Fixture.Table->ColumnsStructs[1].GetMutable<FOutputFloatColumn>().RowValues[0] = 1;
	Fixture.Character->GetMesh()->SetAnimInstanceClass(nullptr);
	TestFalse(TEXT("Missing animation instance is rejected"), Fixture.Character->RequestPlayAnimMontage(FirstTag));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharacterAnimMontageCancelTest, "IronicRPG.RPGCore.Animation.CancelByTag",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharacterAnimMontageCancelTest::RunTest(const FString& Parameters)
{
	using namespace CharacterAnimationTests;
	FFixture F;
	UAnimInstance* Anim = F.Character->GetMesh()->GetAnimInstance();
	TestTrue(TEXT("Play API is exposed to Blueprint"),
		ABaseCharacter::StaticClass()->FindFunctionByName(TEXT("RequestPlayAnimMontage"))->HasAnyFunctionFlags(FUNC_BlueprintCallable));
	TestTrue(TEXT("Cancel API is exposed to Blueprint"),
		ABaseCharacter::StaticClass()->FindFunctionByName(TEXT("CancelAnimMontageByTag"))->HasAnyFunctionFlags(FUNC_BlueprintCallable));
	TestTrue(TEXT("Starts first montage"), F.Character->RequestPlayAnimMontage(FirstTag));
	TestFalse(TEXT("An unrelated tag does not stop it"), F.Character->CancelAnimMontageByTag(SecondTag, 0.f));
	TestTrue(TEXT("Unrelated montage keeps playing"), Anim->Montage_IsPlaying(F.First));
	TestFalse(TEXT("Empty tag does not stop all montages"), F.Character->CancelAnimMontageByTag(FGameplayTag(), 0.f));
	TestFalse(TEXT("Missing chooser row does not stop all montages"), F.Character->CancelAnimMontageByTag(MissingTag, 0.f));
	TestTrue(TEXT("Matching tag cancels"), F.Character->CancelAnimMontageByTag(FirstTag, 0.f));
	TestFalse(TEXT("Selected montage stops"), Anim->Montage_IsPlaying(F.First));
	TestFalse(TEXT("Repeated cancellation is a no-op"), F.Character->CancelAnimMontageByTag(FirstTag, 0.f));
	TestTrue(TEXT("Cancel does not blacklist future requests"), F.Character->RequestPlayAnimMontage(FirstTag));
	F.Table->ResultsStructs[0].GetMutable<FSoftAssetChooser>().Asset = F.Second;
	F.Table->Compile(true);
	TestTrue(TEXT("Cancellation remembers the original chooser selection"), F.Character->CancelAnimMontageByTag(FirstTag, 0.f));
	TestFalse(TEXT("Original montage stops after chooser context changes"), Anim->Montage_IsPlaying(F.First));
	Anim->Montage_Play(F.Second);
	TestTrue(TEXT("Chooser can cancel a montage started outside the play API"), F.Character->CancelAnimMontageByTag(FirstTag, 0.f));
	TestFalse(TEXT("External playback stops"), Anim->Montage_IsPlaying(F.Second));
	return true;
}

namespace CharacterAnimationTests
{
	struct FColdFixture : FFixture
	{
		FString MountRoot;
		FString Directory;
		FString Filename;
		FSoftObjectPath ColdPath;
		TSharedPtr<const FCharacterAnimMontageRequest> Request;
		TSharedPtr<FStreamableHandle> SharedLoad;
		int32 TicksRemaining = 10;
		double Deadline = FPlatformTime::Seconds() + 20.0;
		bool bExpectPlaying = false;
		bool bExpectReplacement = false;
		int32 SettledNotifications = 0;

		bool CreateColdMontage()
		{
			// Settle earlier fixtures before forcing GC to unload this test's package.
			FlushAsyncLoading();
			const FString Id = FGuid::NewGuid().ToString(EGuidFormats::Digits);
			MountRoot = TEXT("/RPGMontageTest") + Id + TEXT("/");
			Directory = FPaths::ConvertRelativePathToFull(FPaths::ProjectSavedDir() / TEXT("Automation/AnimMontage") / Id) + TEXT("/");
			IFileManager::Get().MakeDirectory(*Directory, true);
			FPackageName::RegisterMountPoint(MountRoot, Directory);
			UPackage* Package = CreatePackage(*(MountRoot + TEXT("Cold")));
			UAnimMontage* Cold = DuplicateObject<UAnimMontage>(First, Package, TEXT("Cold"));
			Cold->SetFlags(RF_Public | RF_Standalone);
			Filename = Directory + TEXT("Cold.uasset");
			FSavePackageArgs Args;
			Args.TopLevelFlags = RF_Public | RF_Standalone;
			Args.SaveFlags = SAVE_NoError;
			if (!UPackage::SavePackage(Package, Cold, *Filename, Args)) { return false; }
			ColdPath = FSoftObjectPath(Cold);
			Table->ResultsStructs[0].GetMutable<FSoftAssetChooser>().Asset = ColdPath;
			Table->Compile(true);
			Cold->ClearFlags(RF_Standalone);
			Package->SetDirtyFlag(false);
			CollectGarbage(RF_NoFlags);
			return ColdPath.ResolveObject() == nullptr;
		}

		~FColdFixture()
		{
			Character->CancelPendingAnimMontageRequest(Request);
			SharedLoad.Reset();
			FlushAsyncLoading();
			if (UPackage* Package = FindPackage(nullptr, *ColdPath.GetLongPackageName())) { ResetLoaders(Package); }
			FPackageName::UnRegisterMountPoint(MountRoot, Directory);
			IFileManager::Get().Delete(*Filename);
			IFileManager::Get().DeleteDirectory(*Directory, false, false);
		}
	};
}

DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FVerifyAnimMontageLoad,
	TSharedPtr<CharacterAnimationTests::FColdFixture>, Fixture, FAutomationTestBase*, Test);
bool FVerifyAnimMontageLoad::Update()
{
	if (FPlatformTime::Seconds() > Fixture->Deadline)
	{
		Test->AddError(TEXT("Timed out waiting for montage load completion"));
		return true;
	}
	if (Fixture->SharedLoad && !Fixture->SharedLoad->HasLoadCompleted()) { return false; }
	if (!Fixture->Request->bFinished) { return false; }
	if (--Fixture->TicksRemaining > 0) { return false; }
	UAnimInstance* Anim = Fixture->Character->GetMesh()->GetAnimInstance();
	UAnimMontage* Cold = Cast<UAnimMontage>(Fixture->ColdPath.ResolveObject());
	Test->TestNotNull(TEXT("The montage finishes loading for an independent consumer"), Cold);
	Test->TestEqual(TEXT("Completed request has the expected result"), Fixture->Request->bSucceeded, Fixture->bExpectPlaying);
	Test->TestEqual(TEXT("Each pending request settles exactly once"), Fixture->SettledNotifications, 1);
	Test->TestEqual(TEXT("Canceled loads never play after their completion callback"),
		Cold && Anim && Anim->Montage_IsPlaying(Cold), Fixture->bExpectPlaying);
	if (Fixture->bExpectReplacement)
	{
		Test->TestTrue(TEXT("New playback survives late completion of the old request"), Anim->Montage_IsPlaying(Fixture->Second));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharacterAnimMontageAsyncTest, "IronicRPG.RPGCore.Animation.AsyncLoadAndCancel",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharacterAnimMontageAsyncTest::RunTest(const FString& Parameters)
{
	using namespace CharacterAnimationTests;
	for (const int32 Scenario : { 0, 1, 2, 3, 4, 5, 6 })
	{
		const auto F = MakeShared<FColdFixture>();
		if (!TestTrue(TEXT("Test montage is genuinely unloaded before requesting"), F->CreateColdMontage())) { return false; }
		F->Request = F->Character->RequestAnimMontageByTag(FirstTag);
		if (!TestTrue(TEXT("Cold montage creates an asynchronous request"), F->Request && !F->Request->bFinished)) { return false; }
		F->Request->OnSettled.AddLambda([Weak = TWeakPtr<FColdFixture>(F)]()
		{
			if (const auto State = Weak.Pin()) { ++State->SettledNotifications; }
		});
		// A separate consumer proves cancellation does not abort shared asset loading globally.
		F->SharedLoad = UAssetManager::GetStreamableManager().RequestAsyncLoad(F->ColdPath);
		F->bExpectPlaying = Scenario == 0;
		if (Scenario == 1)
		{
			TestTrue(TEXT("Pending playback can be canceled by tag"), F->Character->CancelAnimMontageByTag(FirstTag, 0.f));
			TestTrue(TEXT("Canceled request is settled immediately"), F->Request->bFinished && F->Request->bCanceled);
		}
		else if (Scenario == 2)
		{
			TestTrue(TEXT("New play request starts"), F->Character->RequestPlayAnimMontage(SecondTag));
			TestTrue(TEXT("New playback cancels the obsolete pending request"), F->Request->bCanceled);
			F->bExpectReplacement = true;
		}
		else if (Scenario == 3)
		{
			F->Character->CancelPendingAnimMontageRequest(F->Request);
			TestTrue(TEXT("Exact-request cleanup cancels pending playback"), F->Request->bCanceled);
		}
		else if (Scenario == 4)
		{
			F->Request->LoadHandle->WaitUntilComplete();
			TestFalse(TEXT("Load completion callback is still queued"), F->Request->bFinished);
			TestTrue(TEXT("Cancel also suppresses a queued completion"), F->Character->CancelAnimMontageByTag(FirstTag, 0.f));
		}
		else if (Scenario == 5)
		{
			F->World->InitializeActorsForPlay(FURL());
			F->Character->DispatchBeginPlay();
			F->Character->RouteEndPlay(EEndPlayReason::RemovedFromWorld);
			TestTrue(TEXT("EndPlay cancels pending playback"), F->Request->bCanceled);
		}
		else if (Scenario == 6)
		{
			F->Character->GetMesh()->SetAnimInstanceClass(nullptr);
			F->Character->GetMesh()->SetAnimInstanceClass(UAnimInstance::StaticClass());
		}
		ADD_LATENT_AUTOMATION_COMMAND(FVerifyAnimMontageLoad(F, this));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharacterAnimMontageOwnershipTest, "IronicRPG.RPGCore.Animation.ExactInstanceCancellation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharacterAnimMontageOwnershipTest::RunTest(const FString& Parameters)
{
	using namespace CharacterAnimationTests;
	FFixture F;
	UAnimInstance* Anim = F.Character->GetMesh()->GetAnimInstance();
	const auto FirstRequest = F.Character->RequestAnimMontageByTag(FirstTag);
	const FOnMontageEnded FirstEnd = Anim->GetMontageInstanceForID(FirstRequest->MontageInstanceId)->OnMontageEnded;
	const auto Replacement = F.Character->RequestAnimMontageByTag(FirstTag);
	TestTrue(TEXT("Repeated asset playback has a distinct instance identity"), FirstRequest->MontageInstanceId != Replacement->MontageInstanceId);
	TestFalse(TEXT("Old cleanup cannot cancel a replacement instance"), F.Character->CancelAnimMontageRequest(FirstRequest, 0.f));
	TestTrue(TEXT("Replacement is still active"), Anim->GetMontageInstanceForID(Replacement->MontageInstanceId)->IsActive());
	FirstEnd.ExecuteIfBound(F.First, true);
	TestTrue(TEXT("Old completion settles the original playback"), FirstRequest->bPlaybackEnded);
	TestTrue(TEXT("Old completion cannot stop the replacement"), Anim->GetMontageInstanceForID(Replacement->MontageInstanceId)->IsActive());
	int32 EndCount = 0;
	Replacement->OnPlaybackEnded.AddLambda([&EndCount]() { ++EndCount; });
	const FOnMontageEnded ReplacementEnd = Anim->GetMontageInstanceForID(Replacement->MontageInstanceId)->OnMontageEnded;
	TestTrue(TEXT("Exact cleanup stops the owned instance"), F.Character->CancelAnimMontageRequest(Replacement, 0.f));
	ReplacementEnd.ExecuteIfBound(F.First, true);
	ReplacementEnd.ExecuteIfBound(F.First, true);
	TestEqual(TEXT("Playback completion is emitted once"), EndCount, 1);
	Replacement->OnPlaybackEnded.Clear();
	return true;
}

struct FStandbyColdLoadState
{
	TSharedPtr<CharacterAnimationTests::FColdFixture> Fixture;
	TWeakObjectPtr<UCharacterStandbyTestComponent> Standby;
	int32 Step = 0;
	int32 RemainingFrames = 8;
	double Deadline = FPlatformTime::Seconds() + 20.0;
};

DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FCheckStandbyColdLoad,
	TSharedPtr<FStandbyColdLoadState>, State, FAutomationTestBase*, Test);
bool FCheckStandbyColdLoad::Update()
{
	using namespace CharacterAnimationTests;
	auto& F = *State->Fixture;
	auto* Standby = State->Standby.Get();
	if (FPlatformTime::Seconds() > State->Deadline) { Test->AddError(TEXT("Standby cold load timed out")); return true; }
	if (State->Step == 0)
	{
		F.World->GetTimerManager().Tick(0.001f);
		++State->Step;
		return false;
	}
	if (State->Step == 1)
	{
		F.World->GetTimerManager().Tick(0.02f);
		if (!Test->TestEqual(TEXT("Standby genuinely waits for an unloaded montage"), Standby->GetStandbyState(), ECharacterStandbyState::Loading))
		{
			return true;
		}
		F.SharedLoad = UAssetManager::GetStreamableManager().RequestAsyncLoad(F.ColdPath);
		F.Character->AbilitySystemComponent->AddLooseGameplayTag(MissingTag);
		Test->TestEqual(TEXT("A tag event cancels pending standby immediately"), Standby->GetStandbyState(), ECharacterStandbyState::Blocked);
		++State->Step;
		return false;
	}
	if (!F.SharedLoad->HasLoadCompleted() || --State->RemainingFrames > 0) { return false; }
	auto* Montage = Cast<UAnimMontage>(F.ColdPath.ResolveObject());
	Test->TestNotNull(TEXT("Independent consumer still loads the shared asset"), Montage);
	Test->TestFalse(TEXT("Canceled standby never starts after late completion"),
		Montage && F.Character->GetMesh()->GetAnimInstance()->Montage_IsPlaying(Montage));
	Test->TestEqual(TEXT("A canceled callback cannot rearm the timer"), Standby->GetStandbyState(), ECharacterStandbyState::Blocked);
	F.Character->AbilitySystemComponent->RemoveLooseGameplayTag(MissingTag);
	Test->TestEqual(TEXT("Removing the last blocker creates a fresh wait"), Standby->GetStandbyState(), ECharacterStandbyState::Waiting);
	Standby->EndStandby();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStandbyColdLoadTest, "IronicRPG.RPGCore.Standby.AsyncCancellation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStandbyColdLoadTest::RunTest(const FString& Parameters)
{
	using namespace CharacterAnimationTests;
	const auto State = MakeShared<FStandbyColdLoadState>();
	State->Fixture = MakeShared<FColdFixture>();
	auto& F = *State->Fixture;
	if (!TestTrue(TEXT("Standby test montage is genuinely unloaded"), F.CreateColdMontage())) { return false; }
	F.World->InitializeActorsForPlay(FURL());
	F.Character->DispatchBeginPlay();
	auto* Standby = NewObject<UCharacterStandbyTestComponent>(F.Character);
	Standby->Configure(FirstTag, 0.01f, 0.01f);
	// This fixture tests playback lifecycle in isolation from character-data readiness.
	Standby->SetStandbyTagQueries(FGameplayTagQuery(), FGameplayTagQuery::MakeQuery_MatchAnyTags(FGameplayTagContainer(MissingTag)));
	F.Character->AddInstanceComponent(Standby);
	Standby->RegisterComponent();
	State->Standby = Standby;
	ADD_LATENT_AUTOMATION_COMMAND(FCheckStandbyColdLoad(State, this));
	return true;
}
#endif
