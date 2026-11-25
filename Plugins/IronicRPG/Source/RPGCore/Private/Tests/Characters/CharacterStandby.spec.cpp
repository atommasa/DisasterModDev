// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Tests/Characters/CharacterStandbyTestTypes.h"
#include "Characters/CombatSignalSubsystem.h"
#include "Characters/Components/CharacterAbilitySystemComponent.h"
#include "Characters/Components/RPGCharacterMovementComponent.h"
#include "Animation/AnimInstance.h"
#include "Animation/AnimMontage.h"
#include "AIController.h"
#include "Chooser.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/Engine.h"
#include "Engine/SkeletalMesh.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Misc/AutomationTest.h"
#include "NativeGameplayTags.h"
#include "ObjectChooser_Asset.h"
#include "TimerManager.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

namespace StandbyTests
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(IdleTag, "Test.Standby.Idle");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(CustomBlocker, "Test.Standby.Blocker");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Unrelated, "Test.Standby.Unrelated");
	FGameplayTag Fact(const TCHAR* Name) { return FGameplayTag::RequestGameplayTag(FName(Name)); }

	struct FFixture
	{
		UWorld* World;
		ACharacterStandbyTestCharacter* Character;
		URPGCharacterMovementComponent* Movement;
		UCharacterStandbyTestComponent* Standby;
		UCombatSignalSubsystem* Signals;
		FCombatParticipationProvider OriginalProvider;
		TStrongObjectPtr<UChooserTable> Table;
		TStrongObjectPtr<UAnimMontage> Montage;
		bool bGroupCombat = false;
		bool bPartyCombat = false;
		bool bSourceReady = true;

		FFixture(bool bInitialize = true)
		{
			const auto Values = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(true)
				.CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).CreateFXSystem(false);
			World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
			GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
			Signals = World->GetSubsystem<UCombatSignalSubsystem>();
			OriginalProvider = Signals->CombatParticipationProvider;
			Signals->CombatParticipationProvider.BindLambda([this](AActor*)
			{
				return FCombatParticipationInfo{ bSourceReady, bGroupCombat, bPartyCombat };
			});
			Character = World->SpawnActor<ACharacterStandbyTestCharacter>();
			Character->PrepareForSubsystemSpawn(false);
			World->SpawnActor<AAIController>()->Possess(Character);
			Movement = CastChecked<URPGCharacterMovementComponent>(Character->GetCharacterMovement());
			Standby = Character->Standby;
			Standby->Configure(IdleTag);
			Character->GetMesh()->SetSkeletalMeshAsset(LoadObject<USkeletalMesh>(nullptr,
				TEXT("/Game/Characters/Mannequins/Meshes/SKM_Quinn.SKM_Quinn")));
			Character->GetMesh()->SetAnimInstanceClass(UAnimInstance::StaticClass());
			Montage.Reset(LoadObject<UAnimMontage>(nullptr, TEXT("/Game/Characters/Mannequins/Animations/Quinn/AM_Waiting.AM_Waiting")));
			Table.Reset(NewObject<UChooserTable>(Character));
			Table->OutputObjectType = UAnimMontage::StaticClass();
			FSoftAssetChooser Result;
			Result.Asset = Montage.Get();
			Table->FallbackResult = FInstancedStruct::Make(Result);
			UCharacterAsset* Asset = NewObject<UCharacterAsset>(Character);
			FindFProperty<FSoftObjectProperty>(UCharacterAsset::StaticClass(), TEXT("AnimationTable"))
				->SetPropertyValue_InContainer(Asset, FSoftObjectPtr(Table.Get()));
			FindFProperty<FObjectPropertyBase>(ABaseCharacter::StaticClass(), TEXT("CharacterAsset"))
				->SetObjectPropertyValue_InContainer(Character, Asset);
			World->InitializeActorsForPlay(FURL());
			if (bInitialize) { Character->SetCharacterData(FCharacterSaveData()); }
			Movement->SetMovementMode(MOVE_Walking);
			Character->DispatchBeginPlay();
		}

		void SampleInput(bool bHasInput)
		{
			Movement->SetMovementMode(MOVE_None);
			if (bHasInput) { Character->AddMovementInput(FVector::ForwardVector); }
			static_cast<UActorComponent*>(Movement)->TickComponent(0.01f, LEVELTICK_All, &Movement->PrimaryComponentTick);
			Movement->SetMovementMode(MOVE_Walking);
		}

		~FFixture()
		{
			Signals->CombatParticipationProvider = OriginalProvider;
			World->DestroyWorld(false);
			GEngine->DestroyWorldContext(World);
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStandbyEligibilityTest, "IronicRPG.RPGCore.Standby.EligibilityAndOverlap",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStandbyEligibilityTest::RunTest(const FString& Parameters)
{
	using namespace StandbyTests;
	FFixture F;
	TestEqual(TEXT("An initialized grounded character begins waiting"), F.Standby->GetStandbyState(), ECharacterStandbyState::Waiting);
	TestFalse(TEXT("Standby never ticks"), F.Standby->PrimaryComponentTick.bCanEverTick);
	F.Character->CombatComponent->RequestEnterCombat();
	TestEqual(TEXT("Explicit combat blocks"), F.Standby->GetStandbyState(), ECharacterStandbyState::Blocked);
	F.Movement->SetMovementMode(MOVE_Falling);
	F.Character->CombatComponent->RequestExitCombat();
	TestEqual(TEXT("Exiting combat cannot clear the airborne blocker"), F.Standby->GetStandbyState(), ECharacterStandbyState::Blocked);
	F.Movement->SetMovementMode(MOVE_Walking);
	TestEqual(TEXT("Landing clears the last blocker and restarts waiting"), F.Standby->GetStandbyState(), ECharacterStandbyState::Waiting);
	F.SampleInput(true);
	TestTrue(TEXT("Movement exposes an input snapshot"), F.Movement->HasMovementInput());
	TestEqual(TEXT("Held movement input blocks"), F.Standby->GetStandbyState(), ECharacterStandbyState::Blocked);
	F.SampleInput(false);
	TestEqual(TEXT("Releasing input restarts waiting"), F.Standby->GetStandbyState(), ECharacterStandbyState::Waiting);
	TestFalse(TEXT("Synthetic facts are never written into ASC"),
		F.Character->AbilitySystemComponent->HasMatchingGameplayTag(Fact(TEXT("Standby.Fact.Ready"))));
	APlayerController* Player = F.World->SpawnActor<APlayerController>();
	Player->Possess(F.Character);
	Player->SetPlayerState(nullptr);
	F.Standby->ReevaluateStandby();
	TestTrue(TEXT("Current player control does not depend on a PlayerState"),
		F.Standby->GetStandbyContextTags().HasTag(Fact(TEXT("Standby.Fact.PlayerControlled"))));
	Player->UnPossess();
	TestFalse(TEXT("Unpossession immediately clears current player control"),
		F.Standby->GetStandbyContextTags().HasTag(Fact(TEXT("Standby.Fact.PlayerControlled"))));
	F.Standby->EndStandby();
	F.Character->CombatComponent->RequestEnterCombat();
	F.Character->CombatComponent->RequestExitCombat();
	TestEqual(TEXT("Source notifications cannot re-enable disabled standby"), F.Standby->GetStandbyState(), ECharacterStandbyState::Disabled);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStandbyRulesTest, "IronicRPG.RPGCore.Standby.DataDrivenRulesAndReadiness",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStandbyRulesTest::RunTest(const FString& Parameters)
{
	using namespace StandbyTests;
	FFixture F(false);
	TestEqual(TEXT("Character initialization is required by the default rules"), F.Standby->GetStandbyState(), ECharacterStandbyState::Blocked);
	F.Character->SetCharacterData(FCharacterSaveData());
	TestEqual(TEXT("Initialization event refreshes the snapshot"), F.Standby->GetStandbyState(), ECharacterStandbyState::Waiting);
	F.bSourceReady = false;
	F.Signals->NotifyCombatContextChanged();
	TestFalse(TEXT("Unknown combat state is not treated as peaceful"), F.Standby->IsStandbyEligible());
	F.bSourceReady = true;
	F.bGroupCombat = true;
	F.Signals->NotifyCombatContextChanged();
	TestFalse(TEXT("Group participation does not require the individual flag"), F.Character->CombatComponent->IsInCombat());
	TestFalse(TEXT("Group participation still blocks standby"), F.Standby->IsStandbyEligible());
	F.bGroupCombat = false;
	F.bPartyCombat = true;
	F.Signals->NotifyCombatContextChanged();
	TestTrue(TEXT("Party combat is separately configurable and not blocked by default"), F.Standby->IsStandbyEligible());
	FGameplayTagContainer Blockers;
	Blockers.AddTag(CustomBlocker);
	Blockers.AddTag(Fact(TEXT("Standby.Fact.PartyInCombat")));
	F.Standby->SetStandbyTagQueries(F.Standby->GetRequiredRules(), FGameplayTagQuery::MakeQuery_MatchAnyTags(Blockers));
	TestFalse(TEXT("A rules change can block party combat without evaluator changes"), F.Standby->IsStandbyEligible());
	F.bPartyCombat = false;
	F.Signals->NotifyCombatContextChanged();
	F.Character->AbilitySystemComponent->AddLooseGameplayTag(CustomBlocker);
	TestFalse(TEXT("A new ASC blocker works without any new event handler"), F.Standby->IsStandbyEligible());
	F.Character->AbilitySystemComponent->RemoveLooseGameplayTag(CustomBlocker);
	TestTrue(TEXT("Removing the custom blocker restores eligibility"), F.Standby->IsStandbyEligible());
	F.Standby->SetStandbyTagQueries(FGameplayTagQuery(), FGameplayTagQuery());
	TestTrue(TEXT("Empty queries mean no extra requirements or blockers"), F.Standby->IsStandbyEligible());
	F.Standby->Configure(IdleTag, 0.f, 0.f);
	F.Standby->ReevaluateStandby();
	TestFalse(TEXT("Zero intervals are rejected instead of creating a retry loop"), F.Standby->IsStandbyEligible());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStandbySuppressionTest, "IronicRPG.RPGCore.Standby.SuppressionOwnership",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStandbySuppressionTest::RunTest(const FString& Parameters)
{
	using namespace StandbyTests;
	FFixture F;
	AActor* A = F.World->SpawnActor<AActor>();
	AActor* B = F.World->SpawnActor<AActor>();
	const FGuid First = F.Standby->AcquireStandbySuppression(A, CustomBlocker);
	const FGuid Second = F.Standby->AcquireStandbySuppression(A, CustomBlocker);
	const FGuid Third = F.Standby->AcquireStandbySuppression(B, CustomBlocker);
	TestFalse(TEXT("Suppression blocks"), F.Standby->IsStandbyEligible());
	TestFalse(TEXT("Another source cannot release a handle"), F.Standby->ReleaseStandbySuppression(B, First));
	TestTrue(TEXT("A releases one handle"), F.Standby->ReleaseStandbySuppression(A, First));
	TestFalse(TEXT("Repeated reason still has outstanding owners"), F.Standby->IsStandbyEligible());
	A->Destroy();
	TestFalse(TEXT("Ending A cannot release B"), F.Standby->IsStandbyEligible());
	TestTrue(TEXT("B releases its own handle"), F.Standby->ReleaseStandbySuppression(B, Third));
	TestTrue(TEXT("The last owner restores waiting"), F.Standby->IsStandbyEligible());
	TestFalse(TEXT("A stale handle cannot affect future state"), F.Standby->ReleaseStandbySuppression(A, Second));
	F.Character->RouteEndPlay(EEndPlayReason::RemovedFromWorld);
	F.Signals->NotifyCombatContextChanged();
	TestEqual(TEXT("EndPlay cannot be rearmed by a late notification"), F.Standby->GetStandbyState(), ECharacterStandbyState::Disabled);
	return true;
}

struct FStandbyScheduleState
{
	TSharedPtr<StandbyTests::FFixture> Fixture;
	int32 Step = 0;
	FOnMontageEnded OldEnd;
};

DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FCheckStandbySchedule, TSharedPtr<FStandbyScheduleState>, State, FAutomationTestBase*, Test);
bool FCheckStandbySchedule::Update()
{
	auto& F = *State->Fixture;
	UAnimInstance* Anim = F.Character->GetMesh()->GetAnimInstance();
	switch (State->Step++)
	{
	case 0:
		F.World->GetTimerManager().Tick(0.01f);
		return false;
	case 1:
	{
		F.World->GetTimerManager().Tick(0.04f);
		const float Before = F.Standby->GetRemainingStandbyTime();
		Test->TestTrue(TEXT("The timer has genuinely advanced"), Before < 0.1f && Before > 0.f);
		F.Character->AbilitySystemComponent->AddLooseGameplayTag(StandbyTests::Unrelated);
		Test->TestEqual(TEXT("An unrelated tag change does not reset waiting"), F.Standby->GetRemainingStandbyTime(), Before);
		F.Standby->NotifyActivity();
		Test->TestEqual(TEXT("Meaningful activity starts a full new wait"), F.Standby->GetRemainingStandbyTime(), 0.1f);
		return false;
	}
	case 2:
	{
		F.World->GetTimerManager().Tick(0.11f);
		if (!Test->TestEqual(TEXT("The timer starts a standby montage"), F.Standby->GetStandbyState(), ECharacterStandbyState::Playing)) { return true; }
		Test->TestEqual(TEXT("No next timer is scheduled while playing"), F.Standby->GetRemainingStandbyTime(), 0.f);
		FAnimMontageInstance* Instance = Anim->GetActiveInstanceForMontage(F.Montage.Get());
		if (!Test->TestNotNull(TEXT("The exact playing instance exists"), Instance)) { return true; }
		State->OldEnd = Instance->OnMontageEnded;
		Instance->Stop(FAlphaBlend(0.f));
		State->OldEnd.ExecuteIfBound(F.Montage.Get(), false);
		Test->TestEqual(TEXT("Own playback completion schedules the next wait"), F.Standby->GetStandbyState(), ECharacterStandbyState::Waiting);
		return false;
	}
	case 3:
	{
		F.World->GetTimerManager().Tick(0.11f);
		Test->TestEqual(TEXT("A second standby starts"), F.Standby->GetStandbyState(), ECharacterStandbyState::Playing);
		Anim->Montage_Play(F.Montage.Get());
		const int32 ReplacementId = Anim->GetActiveInstanceForMontage(F.Montage.Get())->GetInstanceID();
		F.Standby->EndStandby();
		Test->TestTrue(TEXT("Disabling standby never stops an external replacement using the same montage"),
			Anim->GetMontageInstanceForID(ReplacementId)->IsActive());
		State->OldEnd.ExecuteIfBound(F.Montage.Get(), false);
		Test->TestEqual(TEXT("An old completion cannot re-enable standby"), F.Standby->GetStandbyState(), ECharacterStandbyState::Disabled);
		return true;
	}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStandbyScheduleTest, "IronicRPG.RPGCore.Standby.SchedulingAndPlaybackOwnership",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStandbyScheduleTest::RunTest(const FString& Parameters)
{
	const auto State = MakeShared<FStandbyScheduleState>();
	State->Fixture = MakeShared<StandbyTests::FFixture>();
	ADD_LATENT_AUTOMATION_COMMAND(FCheckStandbySchedule(State, this));
	return true;
}
#endif
