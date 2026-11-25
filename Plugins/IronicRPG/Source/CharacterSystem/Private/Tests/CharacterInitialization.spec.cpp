// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "CharacterSubsystem.h"
#include "Tests/CharacterInitializationTestTypes.h"
#include "CharacterSaveModule.h"
#include "Characters/Components/CharacterAbilitySystemComponent.h"
#include "Characters/Attributes/CombatAttributeSet.h"
#include "Engine/AssetManager.h"
#include "Components/SkeletalMeshComponent.h"
#include "Components/SceneCaptureComponent2D.h"
#include "Engine/SceneCapture2D.h"
#include "Engine/TextureRenderTarget2D.h"
#include "Kismet/KismetRenderingLibrary.h"
#include "HAL/FileManager.h"
#include "Misc/Paths.h"
#include "Engine/Engine.h"
#include "HAL/IConsoleManager.h"
#include "Engine/GameInstance.h"
#include "Misc/AutomationTest.h"
#include "Settings/CharacterSystemSettings.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"
#include "UObject/Package.h"

namespace CharacterInitializationTests
{
	struct FFixture
	{
		TStrongObjectPtr<UGameInstance> GameInstance;
		TStrongObjectPtr<UCharacterAsset> Asset;
		UCharacterSubsystem* Subsystem = nullptr;
		UWorld* World = nullptr;
		FActorSpawnParameters Params;
		FCharacterSaveData OriginalDefaultData;
		TSoftObjectPtr<UCurveTable> OriginalGrowthTable;
		TSoftObjectPtr<UChooserTable> OriginalAnimationTable;
		int32 OriginalDelayFrames = 1;

		FFixture()
		{
			IConsoleVariable* Delay = IConsoleManager::Get().FindConsoleVariable(TEXT("s.StreamableDelegateDelayFrames"));
			OriginalDelayFrames = Delay->GetInt();
			Delay->Set(0, ECVF_SetByCode);
			GameInstance.Reset(NewObject<UGameInstance>(GEngine));
			GameInstance->InitializeStandalone(FName(*FGuid::NewGuid().ToString()));
			World = GameInstance->GetWorld();
			const TArray<UCharacterSubsystem*> Subsystems = GameInstance->GetSubsystemArrayCopy<UCharacterSubsystem>();
			check(!Subsystems.IsEmpty());
			Subsystem = Subsystems[0];
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			World->InitializeActorsForPlay(FURL());
			Asset.Reset(LoadObject<UCharacterAsset>(nullptr, TEXT("/Game/DataAssets/Character/DA_Atom.DA_Atom")));
			check(Asset.IsValid());
			OriginalDefaultData = Asset->GetDefaultData();
			OriginalGrowthTable = Asset->GetGrowthTable();
			OriginalAnimationTable = Asset->GetAnimationTable();
			*FindFProperty<FStructProperty>(UCharacterAsset::StaticClass(), TEXT("DefaultData"))->ContainerPtrToValuePtr<FCharacterSaveData>(Asset.Get()) =
				FCharacterSaveData();
			FindFProperty<FSoftObjectProperty>(UCharacterAsset::StaticClass(), TEXT("GrowthTable"))->SetObjectPropertyValue_InContainer(Asset.Get(), nullptr);
			FindFProperty<FSoftObjectProperty>(UCharacterAsset::StaticClass(), TEXT("AnimationTable"))->
				SetObjectPropertyValue_InContainer(Asset.Get(), nullptr);
			if (TSharedPtr<FStreamableHandle> Handle = UAssetManager::Get().LoadPrimaryAsset(Asset->GetPrimaryAssetId(), { "Character", "UI" }))
			{
				Handle->WaitUntilComplete();
			}
		}

		~FFixture()
		{
			GameInstance->Shutdown();
			World->DestroyWorld(false);
			GEngine->DestroyWorldContext(World);
			*FindFProperty<FStructProperty>(UCharacterAsset::StaticClass(), TEXT("DefaultData"))->ContainerPtrToValuePtr<FCharacterSaveData>(Asset.Get()) =
				OriginalDefaultData;
			*FindFProperty<FSoftObjectProperty>(UCharacterAsset::StaticClass(), TEXT("GrowthTable"))->
				ContainerPtrToValuePtr<TSoftObjectPtr<UCurveTable>>(Asset.Get()) = OriginalGrowthTable;
			*FindFProperty<FSoftObjectProperty>(UCharacterAsset::StaticClass(), TEXT("AnimationTable"))->
				ContainerPtrToValuePtr<TSoftObjectPtr<UChooserTable>>(Asset.Get()) = OriginalAnimationTable;
			IConsoleManager::Get().FindConsoleVariable(TEXT("s.StreamableDelegateDelayFrames"))->Set(OriginalDelayFrames, ECVF_SetByCode);
		}

		ACharacterInitializationTestCharacter* SpawnPlaced()
		{
			ACharacterInitializationTestCharacter* Character = World->SpawnActor<ACharacterInitializationTestCharacter>(Params);
			Character->SetPlacedId(Asset->GetId());
			Character->DispatchBeginPlay();
			return Character;
		}
	};
}
using namespace CharacterInitializationTests;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharacterPlacedRegistryTest, "IronicRPG.CharacterSystem.Placed.SharedDefinitionAndEndPlay",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharacterPlacedRegistryTest::RunTest(const FString& Parameters)
{
	FFixture Fixture;
	ACharacterInitializationTestCharacter* First = Fixture.SpawnPlaced();
	ACharacterInitializationTestCharacter* Second = Fixture.SpawnPlaced();
	TestTrue(TEXT("Placed instances have different GUIDs"), First->GetInstanceId() != Second->GetInstanceId());
	TestNull(TEXT("Pending initialization is not registered"), Fixture.Subsystem->FindCharacterByInstanceId(First->GetInstanceId()));
	First->CompletePreload();
	Second->CompletePreload();
	TestEqual(TEXT("Both instances of the definition register"), Fixture.Subsystem->FindCharactersById(Fixture.Asset->GetId()).Num(), 2);
	TestTrue(TEXT("Repeated registration is idempotent"), Fixture.Subsystem->RegisterCharacter(First));
	TestEqual(TEXT("No duplicate entries"), Fixture.Subsystem->FindCharactersById(Fixture.Asset->GetId()).Num(), 2);
	const FGuid FirstGuid = First->GetInstanceId();
	First->Destroy();
	TestNull(TEXT("Destroy unregisters immediately"), Fixture.Subsystem->FindCharacterByInstanceId(FirstGuid));
	Second->RouteEndPlay(EEndPlayReason::RemovedFromWorld);
	TestEqual(TEXT("Level removal unregisters the other instance"), Fixture.Subsystem->FindCharactersById(Fixture.Asset->GetId()).Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharacterInitializationLifetimeTest, "IronicRPG.CharacterSystem.Initialization.CanceledAndSuperseded",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharacterInitializationLifetimeTest::RunTest(const FString& Parameters)
{
	FFixture Fixture;
	ACharacterInitializationTestCharacter* Character = Fixture.SpawnPlaced();
	TFunction<void()> StalePreload = Character->TakePreload();
	const auto Replacement = Character->InitializeCharacterAsync(Fixture.Asset.Get(), FCharacterSaveData());
	if (StalePreload) { StalePreload(); }
	TestFalse(TEXT("Superseded preload cannot make the actor ready"), Character->IsCharacterDataInitialized());
	Character->CompletePreload();
	TestTrue(TEXT("Replacement becomes ready"), Character->IsCharacterDataInitialized());
	const auto Pending = Character->InitializeCharacterAsync(Fixture.Asset.Get(), FCharacterSaveData());
	TFunction<void()> LatePreload = Character->TakePreload();
	Character->RouteEndPlay(EEndPlayReason::RemovedFromWorld);
	if (LatePreload) { LatePreload(); }
	TestFalse(TEXT("Late callback after unload cannot initialize"), Character->IsCharacterDataInitialized());
	TestFalse(TEXT("Ended actor cannot register"), Fixture.Subsystem->RegisterCharacter(Character));
	TestEqual(TEXT("Unload leaves no registry entry"), Fixture.Subsystem->FindCharactersById(Fixture.Asset->GetId()).Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharacterInitializationCoalescingTest, "IronicRPG.CharacterSystem.Initialization.DuplicateRequestAndMissingAsset",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharacterInitializationCoalescingTest::RunTest(const FString& Parameters)
{
	FFixture Fixture;
	ACharacterInitializationTestCharacter* Character = Fixture.SpawnPlaced();
	const auto Duplicate = Character->InitializeCharacterAsync(Fixture.Asset->GetId(), FCharacterSaveData());
	TestEqual(TEXT("Duplicate pending Id request shares preload"), Character->PreloadCount, 1);
	TFunction<void()> OldPreload = Character->TakePreload();
	FCharacterSaveData ChangedData;
	ChangedData.bIsSaveData = true;
	ChangedData.Attributes.Add(UCombatAttributeSet::GetAttackAttribute(), 17.f);
	const auto ChangedRequest = Character->InitializeCharacterAsync(Fixture.Asset->GetId(), ChangedData);
	TestEqual(TEXT("Changed data for the same Id starts a new initialization"), Character->PreloadCount, 2);
	if (OldPreload) { OldPreload(); }
	TestFalse(TEXT("Old data cannot complete the replacement request"), Character->IsCharacterDataInitialized());
	Character->CompletePreload();
	TestEqual(TEXT("The latest save data wins"), Character->GetCharacterData().Attributes.FindRef(UCombatAttributeSet::GetAttackAttribute()), 17.f);
	const auto Failed = Character->InitializeCharacterAsync(FRPGId(TEXT("c9999")), FCharacterSaveData());
	TestFalse(TEXT("Missing asset does not mark ready"), Character->IsCharacterDataInitialized());
	TestTrue(TEXT("Missing asset completes with a failure"), Failed.IsDone() && !Failed.GetResult().IsSuccess());
	TestEqual(TEXT("Failed actor is not returned by registry queries"), Fixture.Subsystem->FindCharactersById(Fixture.Asset->GetId()).Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharacterSaveIsolationTest, "IronicRPG.CharacterSystem.Save.PlacedDefaultsAndLegacySpawnData",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharacterSaveIsolationTest::RunTest(const FString& Parameters)
{
	FFixture Fixture;
	FCharacterSaveData Saved;
	Saved.bIsSaveData = true;
	const FGameplayAttribute Attack = UCombatAttributeSet::GetAttackAttribute();
	Saved.Attributes.Add(Attack, 17.f);
	Fixture.Subsystem->CharacterDataMap.Add(Fixture.Asset->GetId(), Saved);
	ACharacterInitializationTestCharacter* Placed = Fixture.SpawnPlaced();
	Placed->CompletePreload();
	TestEqual(TEXT("Placed role uses asset defaults even if the Id is in party saves"),
		Placed->GetCharacterData().Attributes.Contains(Attack), false);
	Fixture.Subsystem->SaveCharacterDataToMap(Placed);
	Placed->Destroy();
	TestEqual(TEXT("Placed actor cannot overwrite party data"), Fixture.Subsystem->CharacterDataMap[Fixture.Asset->GetId()].Attributes.FindRef(Attack), 17.f);
	ACharacterInitializationTestCharacter* Spawned = Cast<ACharacterInitializationTestCharacter>(
		Fixture.Subsystem->SpawnCharacterByAsset(Fixture.Asset.Get(), ACharacterInitializationTestCharacter::StaticClass()));
	TestNotNull(TEXT("Legacy by-asset API returns the shell"), Spawned);
	if (!Spawned) { return false; }
	Spawned->DispatchBeginPlay();
	Spawned->CompletePreload();
	TestEqual(TEXT("Subsystem spawn loads existing map data"), Spawned->GetCharacterData().Attributes.FindRef(Attack), 17.f);
	FCharacterSaveData Changed = Spawned->GetCharacterData();
	Changed.Attributes.Add(Attack, 23.f);
	Spawned->InitCharacterData(Fixture.Asset.Get(), Changed);
	Spawned->CompletePreload();
	Spawned->Destroy();
	TestEqual(TEXT("Managed EndPlay captures final data"), Fixture.Subsystem->CharacterDataMap[Fixture.Asset->GetId()].Attributes.FindRef(Attack), 23.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharacterRegistryIsolationTest, "IronicRPG.CharacterSystem.Registry.GameInstanceIsolationAndGuidCollision",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharacterRegistryIsolationTest::RunTest(const FString& Parameters)
{
	FFixture FirstWorld;
	FFixture OtherWorld;
	ACharacterInitializationTestCharacter* First = FirstWorld.SpawnPlaced();
	First->CompletePreload();
	TestNull(TEXT("Other GameInstance cannot observe the actor"), OtherWorld.Subsystem->FindCharacterByInstanceId(First->GetInstanceId()));
	TestFalse(TEXT("Cross GameInstance registration is rejected"), OtherWorld.Subsystem->RegisterCharacter(First));
	ACharacterInitializationTestCharacter* Duplicate = FirstWorld.SpawnPlaced();
	Duplicate->SetInstanceId(First->GetInstanceId());
	AddExpectedError(TEXT("Duplicate character InstanceId"), EAutomationExpectedErrorFlags::Contains, 1);
	Duplicate->CompletePreload();
	TestEqual(TEXT("A duplicate authored GUID cannot replace the owner"), FirstWorld.Subsystem->FindCharacterByInstanceId(First->GetInstanceId()),
		static_cast<ABaseCharacter*>(First));
	Duplicate->Destroy();
	TestEqual(TEXT("Unregister uses identity comparison"), FirstWorld.Subsystem->FindCharacterByInstanceId(First->GetInstanceId()),
		static_cast<ABaseCharacter*>(First));
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharacterPartyInitializationTest, "IronicRPG.CharacterSystem.Party.LoadSpawnReuseAndTravel",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharacterPartyInitializationTest::RunTest(const FString& Parameters)
{
	FFixture Fixture;
	FindFProperty<FClassProperty>(UCharacterSubsystem::StaticClass(), TEXT("PlayableCharacterClass"))->SetObjectPropertyValue_InContainer(
		Fixture.Subsystem, ABaseCharacter::StaticClass());
	FCharacterSaveModule Save;
	Save.PlayerPartyIndex = 0;
	Save.PartyMembers = { Fixture.Asset->GetId() };
	FCharacterSaveData Data;
	Data.bIsSaveData = true;
	const FGameplayAttribute Attack = UCombatAttributeSet::GetAttackAttribute();
	Data.Attributes.Add(Attack, 17.f);
	Save.Roster.FindOrAdd(Fixture.Asset->GetId()).bUnlocked = true;
	Save.CharacterData.Add(Fixture.Asset->GetId(), Data);
	FInstancedStruct SaveModule;
	SaveModule.InitializeAs<FCharacterSaveModule>(Save);
	Fixture.Subsystem->LoadDataFrom(SaveModule);
	const auto Spawn = Fixture.Subsystem->SpawnPartyMembersCoreAsync(FVector::ZeroVector, FRotator::ZeroRotator, ESpawnPartyMode::ByPlayerPartyIndex);
	TestTrue(TEXT("Party spawn completes successfully"), Spawn.IsDone() && Spawn.GetResult().IsSuccess());
	ABaseCharacter* Player = Fixture.Subsystem->GetPlayerCharacter();
	TestNotNull(TEXT("Loaded party resolves an initialized player instance"), Player);
	if (!Player) { return false; }
	Player->DispatchBeginPlay();
	TestEqual(TEXT("Spawn-by-Id preserves saved data"), Player->GetCharacterData().Attributes.FindRef(Attack), 17.f);
	const FGuid Guid = Player->GetInstanceId();
	const FRPGId PlayerId = Fixture.Asset->GetId();
	EPartyOperationResult EditResult;
	Fixture.Subsystem->RemovePartyMember(EditResult, PlayerId);
	TestEqual(TEXT("The only live member can be removed from the draft"), EditResult, EPartyOperationResult::Success);
	const auto EmptyConfirm = Fixture.Subsystem->ConfirmPartyEditCoreAsync(
		FVector::ZeroVector, FRotator::ZeroRotator, ESpawnPartyMode::KeepControlSameCharacter);
	TestTrue(TEXT("Confirm rejects an empty draft"), EmptyConfirm.IsDone() && EmptyConfirm.GetResult() == EPartyOperationResult::NoPlayablePartyMember);
	FInstancedStruct EditedSave;
	Fixture.Subsystem->SaveDataTo(EditedSave);
	TestTrue(TEXT("Saving during an edit preserves the committed party"), EditedSave.Get<FCharacterSaveModule>().PartyMembers == TArray<FRPGId>{ PlayerId });
	const auto Reuse = Fixture.Subsystem->SpawnPartyMembersCoreAsync(
		FVector::ZeroVector, FRotator::ZeroRotator, ESpawnPartyMode::KeepControlSameCharacter);
	TestTrue(TEXT("Travel can rebuild the committed party while the draft is empty"), Reuse.IsDone() && Reuse.GetResult().IsSuccess());
	TestTrue(TEXT("Rebuilding the committed party preserves the empty draft"), Fixture.Subsystem->IsPartyEmpty());
	TestEqual(TEXT("Reuse preserves the instance identity"), Fixture.Subsystem->GetPlayerCharacter()->GetInstanceId(), Guid);
	Fixture.Subsystem->AddPartyMember(EditResult, PlayerId);
	TestEqual(TEXT("The original character can be re-added to the draft"), EditResult, EPartyOperationResult::Success);
	const auto Confirm = Fixture.Subsystem->ConfirmPartyEditCoreAsync(
		FVector::ZeroVector, FRotator::ZeroRotator, ESpawnPartyMode::KeepControlSameCharacter);
	TestTrue(TEXT("A valid draft can be confirmed"), Confirm.IsDone() && Confirm.GetResult() == EPartyOperationResult::Success);
	TestEqual(TEXT("Confirm reuses the existing actor"), Fixture.Subsystem->GetPlayerCharacter()->GetInstanceId(), Guid);
	Fixture.Subsystem->PartyTravelStart();
	TestFalse(TEXT("Travel start disables collision"), Player->GetActorEnableCollision());
	Fixture.Subsystem->PartyTravelEnd();
	TestTrue(TEXT("Travel end restores collision"), Player->GetActorEnableCollision());
	Fixture.Subsystem->DespawnPartyMembers();
	TestNull(TEXT("Party despawn unregisters"), Fixture.Subsystem->FindCharacterByInstanceId(Guid));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharacterLatePartyInstanceTest, "IronicRPG.CharacterSystem.Party.LatePartyInstance",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharacterLatePartyInstanceTest::RunTest(const FString&)
{
	auto Fixture = MakeShared<FFixture>();
	auto* Late = Fixture->SpawnPlaced();
	auto* Duplicate = Fixture->SpawnPlaced();
	const double Deadline = FPlatformTime::Seconds() + 10.0;
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Fixture, Late, Duplicate, Deadline]()
	{
		Late->CompletePreload();
		Duplicate->CompletePreload();
		if (!Late->IsCharacterDataInitialized() || !Duplicate->IsCharacterDataInitialized())
		{
			if (FPlatformTime::Seconds() < Deadline) { return false; }
			AddError(TEXT("Timed out waiting for both candidate actors to initialize."));
			return true;
		}
		const FRPGId Id = Fixture->Asset->GetId();
		if (!TestEqual(TEXT("Candidate is already registered"), Fixture->Subsystem->FindCharacterByInstanceId(Late->GetInstanceId()),
			static_cast<ABaseCharacter*>(Late))) { return true; }
		TestFalse(TEXT("Attaching does not recruit an absent member"), Fixture->Subsystem->AttachPartyMemberInstance(Late));
		auto* RosterProperty = FindFProperty<FArrayProperty>(UCharacterSubsystem::StaticClass(), TEXT("PartyMemberIds"));
		auto& Roster = *RosterProperty->ContainerPtrToValuePtr<TArray<FRPGId>>(Fixture->Subsystem);
		Roster.Add(Id);
		TestTrue(TEXT("An initialized actor can fill its existing empty roster slot"), Fixture->Subsystem->AttachPartyMemberInstance(Late));
		TestEqual(TEXT("Late attachment resolves by party ID"), Fixture->Subsystem->GetPartyMemberInstanceById(Id), static_cast<ABaseCharacter*>(Late));
		TestFalse(TEXT("An occupied slot keeps its current actor"), Fixture->Subsystem->AttachPartyMemberInstance(Duplicate));
		TestEqual(TEXT("Attaching does not change the roster"), Fixture->Subsystem->GetPartyMembers().Num(), 1);
		return true;
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharacterRosterTest, "IronicRPG.CharacterSystem.Roster.UnlockLeaveAndPartyGuards",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharacterRosterTest::RunTest(const FString&)
{
	FFixture Fixture;
	UCharacterSubsystem* Characters = Fixture.Subsystem;
	const FRPGId DefaultId = Fixture.Asset->GetId();
	UCharacterSystemSettings* Settings = GetMutableDefault<UCharacterSystemSettings>();
	const TGuardValue<TArray<FRPGId>> PlayableGuard(Settings->PlayableCharacters, {});
	const TGuardValue<TArray<FRPGId>> PartyGuard(Settings->DefaultPartyMembers, { DefaultId });
	const TGuardValue<int32> PlayerIndexGuard(Settings->DefaultPlayerIndex, 0);
	Characters->LoadDataFrom(FInstancedStruct());
	TestTrue(TEXT("Default party members unlock even when omitted from PlayableCharacters"), Characters->GetCharacterRosterState(DefaultId).bUnlocked);
	TestTrue(TEXT("Default party member has initialized character data"), Characters->CharacterDataMap.Contains(DefaultId));
	TestFalse(TEXT("Initial party inclusion does not make the member required"), Characters->IsPartyMemberRequired(DefaultId));

	const FRPGId BenchId(TEXT("c9997"));
	FCharacterSaveModule Save;
	Save.PartyMembers = { DefaultId };
	Save.Roster.FindOrAdd(DefaultId).bUnlocked = true;
	Save.Roster.FindOrAdd(BenchId);
	Save.CharacterData.Add(BenchId, FCharacterSaveData());
	Characters->LoadDataFrom(FInstancedStruct::Make(Save));
	TestFalse(TEXT("A locked character cannot join"), Characters->CanJoinParty(BenchId));
	TestTrue(TEXT("Story unlock grants eligibility"), Characters->UnlockCharacter(BenchId) && Characters->CanJoinParty(BenchId));
	TestFalse(TEXT("Unlock does not add the character to the party"), Characters->IsPartyMember(BenchId));

	EPartyOperationResult Result = EPartyOperationResult::Success;
	Characters->RemovePartyMember(Result, DefaultId);
	TestEqual(TEXT("The player can remove the only entry from the edit array"), Result, EPartyOperationResult::Success);
	TestTrue(TEXT("The menu sees an empty edit array"), Characters->IsPartyEmpty());
	TestTrue(TEXT("Editing leaves the committed member in the live party"), Characters->IsPartyMember(DefaultId));
	Characters->AddPartyMember(Result, DefaultId);
	TestEqual(TEXT("A live member removed from the edit array can be added again"), Result, EPartyOperationResult::Success);
	Characters->AddPartyMember(Result, DefaultId);
	TestEqual(TEXT("Already in party means already in the edit array"), Result, EPartyOperationResult::AlreadyInParty);
	Characters->RemovePartyMember(Result, DefaultId);
	TestEqual(TEXT("Removal by ID only modifies the edit list"), Result, EPartyOperationResult::Success);
	Characters->AddPartyMember(Result, BenchId, 0);
	TestEqual(TEXT("The draft can replace a slot before it is required"), Result, EPartyOperationResult::Success);
	TestTrue(TEXT("A system requirement depends on the committed party"), Characters->SetPartyMemberRequired(DefaultId, true));
	const auto MissingRequired = Characters->ConfirmPartyEditCoreAsync(FVector::ZeroVector, FRotator::ZeroRotator, ESpawnPartyMode::KeepControlSameCharacter);
	TestTrue(TEXT("Confirm rechecks requirements added after the draft was edited"),
		MissingRequired.IsDone() && MissingRequired.GetResult() == EPartyOperationResult::RequiredPartyMember);
	TestTrue(TEXT("A rejected confirm keeps both the draft and the committed party"),
		Characters->GetPartyEditMembers() == TArray<FRPGId>{ BenchId } && Characters->IsPartyMember(DefaultId));
	Characters->DiscardPartyEdit();
	Characters->RemovePartyMember(Result, DefaultId);
	TestEqual(TEXT("Removing a required member by ID is rejected"), Result, EPartyOperationResult::RequiredPartyMember);
	Characters->RemovePartyMemberByIndex(Result, 0);
	TestEqual(TEXT("Removing a required member by slot is rejected"), Result, EPartyOperationResult::RequiredPartyMember);
	Characters->AddPartyMember(Result, BenchId, 0);
	TestEqual(TEXT("Replacing a required member's slot is also rejected"), Result, EPartyOperationResult::RequiredPartyMember);
	TestTrue(TEXT("Rejected draft changes preserve the required slot"), Characters->GetPartyEditMembers() == TArray<FRPGId>{ DefaultId });
	const auto Swap = Characters->SpawnNewPartyMembersCoreAsync({ BenchId }, FVector::ZeroVector, FRotator::ZeroRotator,
		ESpawnPartyMode::KeepControlSameCharacter);
	TestTrue(TEXT("Whole-party replacement respects the requirement"), Swap.IsDone() && !Swap.GetResult().IsSuccess());
	const auto LastLeaves = Characters->BeginCharacterTemporaryLeaveAsync(DefaultId, true);
	TestTrue(TEXT("Last member cannot leave even with an explicit release"), LastLeaves.IsDone() && !LastLeaves.GetResult().IsSuccess());
	TestTrue(TEXT("Failed leave retains the requirement"), Characters->IsPartyMemberRequired(DefaultId));

	Characters->AddPartyMember(Result, BenchId);
	TestEqual(TEXT("The party menu can stage an eligible recruit"), Result, EPartyOperationResult::Success);
	TestTrue(TEXT("Staging does not change the live party"), !Characters->IsPartyMember(BenchId) && Characters->GetPartyIndexById(BenchId) == 1);
	const auto Leave = Characters->BeginCharacterTemporaryLeaveAsync(BenchId);
	TestTrue(TEXT("A bench character can take leave"), Leave.IsDone() && Leave.GetResult().IsSuccess());
	TestEqual(TEXT("A story operation leaves the edit list intact"), Characters->GetPartyIndexById(BenchId), 1);
	const auto AbsentConfirm = Characters->ConfirmPartyEditCoreAsync(FVector::ZeroVector, FRotator::ZeroRotator, ESpawnPartyMode::KeepControlSameCharacter);
	TestTrue(TEXT("Confirm checks the recruit's current roster eligibility"),
		AbsentConfirm.IsDone() && AbsentConfirm.GetResult() == EPartyOperationResult::CharacterUnavailable);
	Characters->RemovePartyMember(Result, BenchId);
	TestEqual(TEXT("The player can remove an absent recruit from the draft"), Result, EPartyOperationResult::Success);
	const TArray<FRPGId> DraftBeforeAdd = Characters->GetPartyEditMembers();
	Characters->AddPartyMember(Result, BenchId);
	TestEqual(TEXT("Add rejects a recruit already on temporary leave"), Result, EPartyOperationResult::CharacterUnavailable);
	Characters->AddPartyMember(Result, BenchId, 1);
	TestEqual(TEXT("Adding directly to a slot also rejects temporary leave"), Result, EPartyOperationResult::CharacterUnavailable);
	TestTrue(TEXT("Rejected additions preserve the draft"), Characters->GetPartyEditMembers() == DraftBeforeAdd);
	TestFalse(TEXT("An absent character cannot join"), Characters->CanJoinParty(BenchId));
	TestTrue(TEXT("An absent character retains their data"), Characters->CharacterDataMap.Contains(BenchId));
	TestEqual(TEXT("The menu sees temporary leave"), Characters->GetCharacterRosterPresentation(BenchId), ECharacterRosterPresentation::TemporarilyAway);

	FInstancedStruct RoundTrip;
	Characters->SaveDataTo(RoundTrip);
	Characters->LoadDataFrom(RoundTrip);
	TestTrue(TEXT("New saves preserve unlock, absence and the party requirement"), Characters->GetCharacterRosterState(BenchId).bUnlocked &&
		Characters->GetCharacterRosterState(BenchId).bTemporarilyAway && Characters->IsPartyMemberRequired(DefaultId));
	TestTrue(TEXT("Ending leave restores eligibility without adding the character"), Characters->EndCharacterTemporaryLeave(BenchId) &&
		Characters->CanJoinParty(BenchId) && !Characters->IsPartyMember(BenchId));
	Characters->AddPartyMember(Result, BenchId);
	TestEqual(TEXT("A returning recruit can be added to the draft again"), Result, EPartyOperationResult::Success);
	return true;
}

struct FCharacterDeferredLoadState
{
	TSharedPtr<FFixture> Fixture;
	TWeakObjectPtr<ACharacterInitializationTestCharacter> EndedCharacter;
	TWeakObjectPtr<ACharacterInitializationTestCharacter> SupersededCharacter;
	TRPGCoroutine<TRPGAsyncResult<>> EndedRequest;
	int32 TicksRemaining = 6;
	int32 ReplacementPreloadCount = 0;
};

DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(
	FCheckCharacterDeferredLoad, TSharedPtr<FCharacterDeferredLoadState>, State, FAutomationTestBase*, Test);
bool FCheckCharacterDeferredLoad::Update()
{
	if (--State->TicksRemaining > 0) { return false; }
	ACharacterInitializationTestCharacter* Ended = State->EndedCharacter.Get();
	ACharacterInitializationTestCharacter* Superseded = State->SupersededCharacter.Get();
	Test->TestTrue(TEXT("Unload settles an outstanding initialization waiter"),
		State->EndedRequest.IsDone() && !State->EndedRequest.GetResult().IsSuccess());
	if (Ended)
	{
		Test->TestEqual(TEXT("Late asset callback does not start preload on an unloaded actor"), Ended->PreloadCount, 0);
		Test->TestFalse(TEXT("Unloaded actor remains uninitialized"), Ended->IsCharacterDataInitialized());
	}
	Test->TestNotNull(TEXT("Replacement actor remains alive"), Superseded);
	if (Superseded)
	{
		Test->TestEqual(TEXT("The stale asset callback cannot repeat the replacement initialization"),
			Superseded->PreloadCount, State->ReplacementPreloadCount);
		Test->TestTrue(TEXT("Replacement remains ready"), Superseded->IsCharacterDataInitialized());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharacterDeferredLoadTest, "IronicRPG.CharacterSystem.Initialization.DeferredAssetCallbackLifetime",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharacterDeferredLoadTest::RunTest(const FString& Parameters)
{
	TSharedPtr<FCharacterDeferredLoadState> State = MakeShared<FCharacterDeferredLoadState>();
	State->Fixture = MakeShared<FFixture>();
	FFixture& Fixture = *State->Fixture;
	UAssetManager::Get().UnloadPrimaryAsset(Fixture.Asset->GetPrimaryAssetId());
	IConsoleManager::Get().FindConsoleVariable(TEXT("s.StreamableDelegateDelayFrames"))->Set(3, ECVF_SetByCode);
	ACharacterInitializationTestCharacter* Ended = Fixture.SpawnPlaced();
	State->EndedCharacter = Ended;
	State->EndedRequest = Ended->InitializeCharacterAsync(Fixture.Asset->GetId(), FCharacterSaveData());
	TestEqual(TEXT("The asset callback is genuinely deferred"), Ended->PreloadCount, 0);
	Ended->RouteEndPlay(EEndPlayReason::RemovedFromWorld);
	ACharacterInitializationTestCharacter* Superseded = Fixture.SpawnPlaced();
	State->SupersededCharacter = Superseded;
	Superseded->InitCharacterData(Fixture.Asset.Get(), FCharacterSaveData());
	Superseded->CompletePreload();
	State->ReplacementPreloadCount = Superseded->PreloadCount;
	ADD_LATENT_AUTOMATION_COMMAND(FCheckCharacterDeferredLoad(State, this));
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharacterNativeAttributesTest, "IronicRPG.CharacterSystem.Native.InfersMissingAttributeSets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharacterNativeAttributesTest::RunTest(const FString& Parameters)
{
	FFixture Fixture;
	ABaseCharacter* Native = Fixture.World->SpawnActor<ABaseCharacter>(Fixture.Params);
	Native->DispatchBeginPlay();
	FCharacterSaveData DefinitionData;
	DefinitionData.Attributes.Add(UCombatAttributeSet::GetHealthAttribute(), 80.0f);
	DefinitionData.Attributes.Add(UCombatAttributeSet::GetMaxHealthAttribute(), 100.0f);
	*FindFProperty<FStructProperty>(UCharacterAsset::StaticClass(), TEXT("DefaultData"))->
		ContainerPtrToValuePtr<FCharacterSaveData>(Fixture.Asset.Get()) =
		DefinitionData;
	const auto Init = Native->InitializeCharacterAsync(Fixture.Asset->GetId(), FCharacterSaveData());
	TestTrue(TEXT("A native actor initializes from the Id without Blueprint configuration"), Init.IsDone() && Init.GetResult().IsSuccess());
	TestEqual(TEXT("The data creates one missing Combat AttributeSet"), Native->AbilitySystemComponent->GetSpawnedAttributes().Num(), 1);
	TestEqual(TEXT("Definition attributes are applied to GAS"),
		Native->AbilitySystemComponent->GetNumericAttribute(UCombatAttributeSet::GetHealthAttribute()), 80.0f);
	Native->InitCharacterDataDefault(Fixture.Asset.Get());
	TestEqual(TEXT("Reload reuses the AttributeSet"), Native->AbilitySystemComponent->GetSpawnedAttributes().Num(), 1);
	TestEqual(TEXT("The native actor registers"), Fixture.Subsystem->FindCharacterByInstanceId(Native->GetInstanceId()), Native);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharacterEditorPlacementTest, "IronicRPG.CharacterSystem.Editor.BlueprintPlacementPreviewAndIdentity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharacterEditorPlacementTest::RunTest(const FString& Parameters)
{
	const UWorld::InitializationValues Values =
		UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(false).CreateNavigation(false).CreateAISystem(false);
	UWorld* World = UWorld::CreateWorld(EWorldType::Editor, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
	UClass* Class = LoadClass<ABaseCharacter>(nullptr, TEXT("/Game/Characters/BP_EnemyCharacter.BP_EnemyCharacter_C"));
	UCharacterAsset* Asset = LoadObject<UCharacterAsset>(nullptr, TEXT("/Game/DataAssets/Character/DA_TestEnemy.DA_TestEnemy"));
	TestNotNull(TEXT("The actual enemy Blueprint loads"), Class);
	TestNotNull(TEXT("The character definition loads"), Asset);
	if (!Class || !Asset) { World->DestroyWorld(false); return false; }
	ABaseCharacter* Character = World->SpawnActor<ABaseCharacter>(Class);
	TestTrue(TEXT("Editor placement immediately creates a persistent instance GUID"), Character->GetInstanceId().IsValid());
	if (!IsRunningCommandlet())
	{
		UWorld* PreviousWorld = GWorld;
		UPackage* Package = Character->GetPackage();
		const bool bWasDirty = Package->IsDirty();
		Package->SetDirtyFlag(false);
		GWorld = World;
		Character->UnregisterAllComponents();
		Character->RegisterAllComponents();
		TestTrue(TEXT("A generated GUID becomes saveable when the editor adopts the world"), Package->IsDirty());
		GWorld = PreviousWorld;
		Package->SetDirtyFlag(bWasDirty);
	}
	FStructProperty* IdProperty = FindFProperty<FStructProperty>(ABaseCharacter::StaticClass(), TEXT("CharacterId"));
	*IdProperty->ContainerPtrToValuePtr<FRPGId>(Character) = Asset->GetId();
	FPropertyChangedEvent Event(FindFProperty<FNameProperty>(FRPGId::StaticStruct(), TEXT("Id")));
	Event.MemberProperty = IdProperty;
	static_cast<UObject*>(Character)->PostEditChangeProperty(Event);
	TestNotNull(TEXT("The definition contains a preview mesh"), Asset->GetDefaultData().CharacterMesh.Get());
	TestEqual(TEXT("Editing CharacterId previews the definition mesh"),
		Character->GetMesh()->GetSkeletalMeshAsset(), Asset->GetDefaultData().CharacterMesh.Get());
	{
		USkeletalMeshComponent* MeshTemplate = CastChecked<USkeletalMeshComponent>(Character->GetMesh()->GetArchetype());
		USkeletalMesh* OriginalTemplateMesh = MeshTemplate->GetSkeletalMeshAsset();
		const FCharacterSaveData DefinitionData = Asset->GetDefaultData();
		MeshTemplate->SetSkeletalMesh(DefinitionData.CharacterMesh);
		FCharacterSaveData WithoutMesh = DefinitionData;
		WithoutMesh.CharacterMesh = nullptr;
		FCharacterSaveData* DefaultData = FindFProperty<FStructProperty>(UCharacterAsset::StaticClass(), TEXT("DefaultData"))->
			ContainerPtrToValuePtr<FCharacterSaveData>(Asset);
		*DefaultData = WithoutMesh;
		static_cast<UObject*>(Character)->PostEditChangeProperty(Event);
		TestEqual(TEXT("Definitions without a mesh preserve the Blueprint's authored mesh"),
			Character->GetMesh()->GetSkeletalMeshAsset(), DefinitionData.CharacterMesh.Get());
		*DefaultData = DefinitionData;
		MeshTemplate->SetSkeletalMesh(OriginalTemplateMesh);
		static_cast<UObject*>(Character)->PostEditChangeProperty(Event);
	}
	const FGuid PlacedGuid = Character->GetInstanceId();
	Character->RerunConstructionScripts();
	TestEqual(TEXT("Construction rerun keeps the authored GUID"), Character->GetInstanceId(), PlacedGuid);
	TestEqual(TEXT("Construction rerun keeps the preview mesh"),
		Character->GetMesh()->GetSkeletalMeshAsset(), Asset->GetDefaultData().CharacterMesh.Get());
	ABaseCharacter* Copy = DuplicateObject<ABaseCharacter>(Character, World->PersistentLevel);
	TestTrue(TEXT("Normal duplicates receive a different GUID"), Copy->GetInstanceId().IsValid() && Copy->GetInstanceId() != PlacedGuid);
	FObjectDuplicationParameters PIEParams(Character, World->PersistentLevel);
	PIEParams.DuplicateMode = EDuplicateMode::PIE;
	ABaseCharacter* PIECopy = CastChecked<ABaseCharacter>(StaticDuplicateObjectEx(PIEParams));
	TestEqual(TEXT("PIE preserves the authored GUID"), PIECopy->GetInstanceId(), PlacedGuid);
	const FGuid BeforeImport = Copy->GetInstanceId();
	static_cast<UObject*>(Copy)->PostEditImport();
	TestTrue(TEXT("Copy/paste generates a new GUID"), Copy->GetInstanceId().IsValid() && Copy->GetInstanceId() != BeforeImport);
	*IdProperty->ContainerPtrToValuePtr<FRPGId>(Character) = FRPGId();
	static_cast<UObject*>(Character)->PostEditChangeProperty(Event);
	const USkeletalMeshComponent* Template = CastChecked<USkeletalMeshComponent>(Character->GetMesh()->GetArchetype());
	TestEqual(TEXT("Clearing the Id removes the previous preview"), Character->GetMesh()->GetSkeletalMeshAsset(), Template->GetSkeletalMeshAsset());
	*IdProperty->ContainerPtrToValuePtr<FRPGId>(Character) = Asset->GetId();
	Character->RegisterAllComponents();
	static_cast<UObject*>(Character)->PostEditUndo();
	TestEqual(TEXT("Undo refreshes preview without changing identity"), Character->GetInstanceId(), PlacedGuid);
	TestEqual(TEXT("Undo restores the selected definition mesh"),
		Character->GetMesh()->GetSkeletalMeshAsset(), Asset->GetDefaultData().CharacterMesh.Get());
	TestFalse(TEXT("Preview does not run runtime initialization"), Character->IsCharacterDataInitialized());
	TestEqual(TEXT("Preview does not create attribute sets"), Character->AbilitySystemComponent->GetSpawnedAttributes().Num(), 0);
	World->DestroyWorld(false);
	return true;
}

struct FCharacterBlueprintVisualState
{
	TSharedPtr<FFixture> Fixture;
	TWeakObjectPtr<ABaseCharacter> Character;
	TStrongObjectPtr<UCharacterAsset> Definition;
	double StartedAt = FPlatformTime::Seconds();
};
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FCheckCharacterBlueprintVisuals,
	TSharedPtr<FCharacterBlueprintVisualState>, State, FAutomationTestBase*, Test);
bool FCheckCharacterBlueprintVisuals::Update()
{
	ABaseCharacter* Character = State->Character.Get();
	if (Character && !Character->IsCharacterDataInitialized() && FPlatformTime::Seconds() - State->StartedAt < 15.0) { return false; }
	Test->TestNotNull(TEXT("The placed Blueprint stays alive"), Character);
	if (Character)
	{
		Test->TestNotNull(TEXT("BeginPlay loads the character definition"), Character->GetCharacterAsset());
		Test->TestTrue(TEXT("The actual Blueprint finishes initialization"), Character->IsCharacterDataInitialized());
		Test->TestEqual(TEXT("BeginPlay applies the definition mesh"),
			Character->GetMesh()->GetSkeletalMeshAsset(), State->Definition->GetDefaultData().CharacterMesh.Get());
		Test->TestFalse(TEXT("Placed NPC is not hidden in game"), Character->IsHidden());
		Test->TestTrue(TEXT("Placed NPC mesh is visible"), Character->GetMesh()->IsVisible());
		Test->TestFalse(TEXT("Placed NPC mesh is not hidden in game"), Character->GetMesh()->bHiddenInGame);
		Test->TestFalse(TEXT("Placed NPC mesh does not require a local owning player to render"), Character->GetMesh()->bOnlyOwnerSee);
		Test->TestTrue(TEXT("Placed NPC mesh renders in the main pass"), Character->GetMesh()->bRenderInMainPass);
		Test->TestFalse(TEXT("Placed NPC has a nonzero scale"), Character->GetActorScale3D().IsNearlyZero());
		Test->TestEqual(TEXT("The placed Blueprint registers"),
			State->Fixture->Subsystem->FindCharacterByInstanceId(Character->GetInstanceId()), Character);
	}
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharacterBlueprintVisualTest, "IronicRPG.CharacterSystem.Placed.BlueprintRuntimeVisuals",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharacterBlueprintVisualTest::RunTest(const FString& Parameters)
{
	TSharedPtr<FCharacterBlueprintVisualState> State = MakeShared<FCharacterBlueprintVisualState>();
	State->Fixture = MakeShared<FFixture>();
	FFixture& Fixture = *State->Fixture;
	State->Definition.Reset(LoadObject<UCharacterAsset>(nullptr, TEXT("/Game/DataAssets/Character/DA_TestEnemy.DA_TestEnemy")));
	TestNotNull(TEXT("The actual enemy definition loads"), State->Definition.Get());
	if (!State->Definition.IsValid()) { return false; }
	UClass* Class = LoadClass<ABaseCharacter>(nullptr, TEXT("/Game/Characters/BP_EnemyCharacter.BP_EnemyCharacter_C"));
	TestNotNull(TEXT("The actual enemy Blueprint loads"), Class);
	if (!Class) { return false; }
	ABaseCharacter* Character = Fixture.World->SpawnActor<ABaseCharacter>(Class, Fixture.Params);
	*FindFProperty<FStructProperty>(ABaseCharacter::StaticClass(), TEXT("CharacterId"))->
		ContainerPtrToValuePtr<FRPGId>(Character) = State->Definition->GetId();
	State->Character = Character;
	// Preserve normal deferred callbacks for cold character-to-ability bundle loading.
	IConsoleManager::Get().FindConsoleVariable(TEXT("s.StreamableDelegateDelayFrames"))->Set(1, ECVF_SetByCode);
	Character->DispatchBeginPlay();
	ADD_LATENT_AUTOMATION_COMMAND(FCheckCharacterBlueprintVisuals(State, this));
	return true;
}


DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FCheckCharacterRenderedMesh,
	TSharedPtr<FCharacterBlueprintVisualState>, State, FAutomationTestBase*, Test);
bool FCheckCharacterRenderedMesh::Update()
{
	ABaseCharacter* Character = State->Character.Get();
	if (Character && !Character->IsCharacterDataInitialized() && FPlatformTime::Seconds() - State->StartedAt < 30.0) { return false; }
	if (!Character || !Character->IsCharacterDataInitialized()) { Test->AddError(TEXT("Rendered NPC did not initialize.")); return true; }
	UWorld* World = State->Fixture->World;
	ASceneCapture2D* Camera = World->SpawnActor<ASceneCapture2D>();
	Camera->SetActorLocation(FVector(300.f, 0.f, 0.f));
	Camera->SetActorRotation(FRotator(0.f, 180.f, 0.f));
	USceneCaptureComponent2D* Capture = Camera->GetCaptureComponent2D();
	UTextureRenderTarget2D* Target = NewObject<UTextureRenderTarget2D>(Camera);
	Target->RenderTargetFormat = RTF_RGBA8;
	Target->ClearColor = FLinearColor::Black;
	Target->InitAutoFormat(512, 512);
	Capture->TextureTarget = Target;
	Capture->CaptureSource = SCS_FinalColorLDR;
	Capture->bCaptureEveryFrame = false;
	Capture->bCaptureOnMovement = false;
	Capture->PrimitiveRenderMode = ESceneCapturePrimitiveRenderMode::PRM_UseShowOnlyList;
	Capture->ShowOnlyActorComponents(Character);
	Capture->ShowFlags.SetLighting(false);
	Capture->ShowFlags.SetFog(false);
	Capture->ShowFlags.SetAtmosphere(false);
	const FString Directory = FPaths::ProjectSavedDir() / TEXT("NPC-Rendering");
	IFileManager::Get().MakeDirectory(*Directory, true);
	const auto CheckCapture = [&](const FString& Name)
	{
		Character->GetMesh()->UpdateBounds();
		Capture->CaptureScene();
		TArray<FColor> Pixels;
		Test->TestTrue(TEXT("GPU capture can be read"), UKismetRenderingLibrary::ReadRenderTarget(World, Target, Pixels));
		const int32 VisiblePixels = Pixels.FilterByPredicate([](const FColor& Pixel) { return Pixel.R > 15 || Pixel.G > 15 || Pixel.B > 15; }).Num();
		UKismetRenderingLibrary::ExportRenderTarget(World, Target, Directory, Name + TEXT(".png"));
		Test->AddInfo(FString::Printf(TEXT("NPC render %s pixels=%d bounds=%s anim=%s"), *Name, VisiblePixels,
			*Character->GetMesh()->Bounds.ToString(), *GetNameSafe(Character->GetMesh()->GetAnimInstance())));
		Test->TestTrue(Name + TEXT(" draws NPC geometry"), VisiblePixels > 100);
	};
	for (int32 Index = 0; Index < 10; ++Index)
	{
		Character->GetMesh()->TickAnimation(1.f / 60.f, false);
		Character->GetMesh()->RefreshBoneTransforms();
	}
	CheckCapture(TEXT("BlueprintAnimation"));
	Character->GetMesh()->SetAnimationMode(EAnimationMode::AnimationSingleNode);
	Character->GetMesh()->RefreshBoneTransforms();
	CheckCapture(TEXT("ReferencePose"));
	Camera->Destroy();
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharacterRenderedMeshTest, "IronicRPG.CharacterSystem.Placed.BlueprintRenderedMesh",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter | EAutomationTestFlags::NonNullRHI)
bool FCharacterRenderedMeshTest::RunTest(const FString& Parameters)
{
	TSharedPtr<FCharacterBlueprintVisualState> State = MakeShared<FCharacterBlueprintVisualState>();
	State->Fixture = MakeShared<FFixture>();
	State->Definition.Reset(LoadObject<UCharacterAsset>(nullptr, TEXT("/Game/DataAssets/Character/DA_TestEnemy.DA_TestEnemy")));
	UClass* Class = LoadClass<ABaseCharacter>(nullptr, TEXT("/Game/Characters/BP_EnemyCharacter.BP_EnemyCharacter_C"));
	if (!Class || !State->Definition.IsValid()) { return false; }
	ABaseCharacter* Character = State->Fixture->World->SpawnActor<ABaseCharacter>(Class, State->Fixture->Params);
	*FindFProperty<FStructProperty>(ABaseCharacter::StaticClass(), TEXT("CharacterId"))->
		ContainerPtrToValuePtr<FRPGId>(Character) = State->Definition->GetId();
	State->Character = Character;
	Character->DispatchBeginPlay();
	ADD_LATENT_AUTOMATION_COMMAND(FCheckCharacterRenderedMesh(State, this));
	return true;
}

#endif
