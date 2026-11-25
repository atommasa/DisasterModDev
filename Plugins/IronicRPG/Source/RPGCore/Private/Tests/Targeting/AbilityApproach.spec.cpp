// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Tests/Targeting/CombatTargetingTestTypes.h"
#include "Targeting/AbilityTask_ApproachActionTarget.h"
#include "Math/PerspectiveMatrix.h"
#include "Math/InverseRotationMatrix.h"
#include "Math/TranslationMatrix.h"
#include "Abilities/AbilityTask_PlayPhaseAndWait.h"
#include "Targeting/AbilityTask_AimAtActionTarget.h"
#include "Targeting/AbilityTask_MeleeContactWindow.h"
#include "Characters/CombatSignalSubsystem.h"
#include "Characters/Components/RPGCharacterMovementComponent.h"
#include "Characters/Components/CharacterAbilitySystemComponent.h"
#include "Abilities/AnimNotify_TriggerEffect.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/RootMotionSource.h"
#include "Misc/AutomationTest.h"
#include "UObject/UnrealType.h"

/** Drives the production phase-targeting entry without rendering a montage. */
struct FApproachPhaseTestAccess
{
	static UAbilityTask_ApproachActionTarget* Start(UAbilityTask_PlayPhaseAndWait* Phase, URPGGameplayAbility& Ability)
	{
		Phase->StartPhaseTargeting(Ability);
		return Phase->PhaseApproachTask.Get();
	}
	static UAbilityTask_MeleeContactWindow* Contact(UAbilityTask_PlayPhaseAndWait* Phase) { return Phase->PhaseContactTask.Get(); }
	static UAbilityTask_AimAtActionTarget* Aim(UAbilityTask_PlayPhaseAndWait* Phase) { return Phase->PhaseAimTask.Get(); }
};

namespace AbilityApproachTests
{
	struct FFixture
	{
		FFixture()
		{
			const auto Values = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(true)
				.CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).CreateFXSystem(false);
			World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
			GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
			Floor = Box(FVector(0, 0, -25), FVector(2000, 2000, 25));
			Source = Spawn<ACombatTargetingTestCharacter>(FVector::ZeroVector);
			Source->GetCapsuleComponent()->SetCapsuleSize(42, 96);
			Source->SetActorLocation(FVector(0, 0, 98));
			Source->SetTeamTag(Team_Ally);
			Target = Spawn<ABaseCharacter>(FVector(280, 0, 98));
			Target->GetCapsuleComponent()->SetCapsuleSize(42, 96);
			Target->SetTeamTag(Team_Enemy);
			Controller = Spawn<APlayerController>(FVector::ZeroVector);
			Controller->Possess(Source);
			Movement = CastChecked<URPGCharacterMovementComponent>(Source->GetCharacterMovement());
			Movement->Activate(true);
			Movement->SetMovementMode(MOVE_Walking);
			ASC = Source->FindComponentByClass<URPGAbilitySystemComponent>();
			ASC->InitAbilityActorInfo(Source, Source);
			Spec = ASC->GiveAbility(FGameplayAbilitySpec(UCombatTargetingTestAbility::StaticClass(), 1));
			Ability = CastChecked<UCombatTargetingTestAbility>(ASC->FindAbilitySpecFromHandle(Spec)->GetPrimaryInstance());
			Asset = NewObject<UAbilityAsset>(Ability);
			Profile = NewObject<UCombatTargetingProfile>(Asset);
			Profile->bRequireLineOfSight = false;
			FindFProperty<FObjectPropertyBase>(UAbilityAsset::StaticClass(), TEXT("TargetingProfile"))->SetObjectPropertyValue_InContainer(Asset, Profile);
			Settings().bEnabled = true;
			Ability->InitAbilityFrom(Asset);
			Source->BuildContext = [this]()
			{
				FCombatTargetingContext Context;
				Context.SourceActor = Source;
				Context.QueryOrigin = Source->GetActorLocation();
				Context.ExplicitCandidates = { Target };
				return Context;
			};
		}
		~FFixture()
		{
			Source->BuildContext = nullptr;
			ASC->CancelAllAbilities();
			World->DestroyWorld(false);
			GEngine->DestroyWorldContext(World);
		}
		template<typename T> T* Spawn(FVector Position)
		{
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			return World->SpawnActor<T>(Position, FRotator::ZeroRotator, Params);
		}
		UBoxComponent* Box(FVector Position, FVector Extent)
		{
			auto* Actor = Spawn<AActor>(Position);
			auto* Component = NewObject<UBoxComponent>(Actor);
			Actor->SetRootComponent(Component);
			Actor->AddInstanceComponent(Component);
			Component->SetMobility(EComponentMobility::Static);
			Component->SetBoxExtent(Extent);
			Component->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
			Component->SetCollisionResponseToAllChannels(ECR_Block);
			Component->RegisterComponent();
			Component->SetWorldLocation(Position);
			return Component;
		}
		FAbilityApproachAssistSettings& Settings()
		{
			return *FindFProperty<FStructProperty>(UAbilityAsset::StaticClass(), TEXT("ApproachAssistSettings"))
				->ContainerPtrToValuePtr<FAbilityApproachAssistSettings>(Asset);
		}
		UAbilityTask_ApproachActionTarget* Start()
		{
			ASC->TryActivateAbility(Spec);
			return Ability->StartActionTargetApproach();
		}
		void Step(float Delta, UAbilityTask_ApproachActionTarget* Task)
		{
			// Exercise the real component override, including its MOVE_None Super path.
			static_cast<UActorComponent*>(Movement)->TickComponent(Delta, LEVELTICK_All, &Movement->PrimaryComponentTick);
			if (Task && Task->GetState() != EGameplayTaskState::Finished) { Task->TickTask(Delta); }
		}
	public:
		UWorld* World;
		ACombatTargetingTestCharacter* Source;
		ABaseCharacter* Target;
		APlayerController* Controller;
		URPGCharacterMovementComponent* Movement;
		URPGAbilitySystemComponent* ASC;
		UCombatTargetingTestAbility* Ability;
		UAbilityAsset* Asset;
		UCombatTargetingProfile* Profile;
		UBoxComponent* Floor;
		FGameplayAbilitySpecHandle Spec;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAbilityApproachReachTest, "IronicRPG.RPGCore.Targeting.Approach.ReachAndCastingLock",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAbilityApproachReachTest::RunTest(const FString& Parameters)
{
	AbilityApproachTests::FFixture F;
	auto* Task = F.Start();
	if (!TestNotNull(TEXT("Approach task starts"), Task)) { return false; }
	TestEqual(TEXT("Eligible ground advance active"), int32(Task->GetApproachStatus().Result), int32(EAbilityApproachResult::Active));
	for (int32 I = 0; I < 10; ++I) { F.Step(0.016f, Task); }
	const double Gap = FVector::Dist2D(F.Source->GetActorLocation(), F.Target->GetActorLocation()) - 84;
	TestTrue(TEXT("Stops at configured surface gap"), Gap >= 49.9 && Gap <= 55.1);
	TestTrue(TEXT("Reached result"), Task->GetApproachStatus().Result == EAbilityApproachResult::Reached);
	TestTrue(TEXT("Casting still locked"), F.Movement->MovementMode == MOVE_None);
	TestTrue(TEXT("Total actual path bounded"), Task->GetApproachStatus().TravelDistance <= 150.01f);
	F.Ability->Finish();
	TestTrue(TEXT("GA restores ground mode"), F.Movement->MovementMode == MOVE_Walking);
	TestTrue(TEXT("No dash velocity retained"), F.Movement->Velocity.IsNearlyZero());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAbilityApproachBudgetTest, "IronicRPG.RPGCore.Targeting.Approach.BudgetAndArrival",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAbilityApproachBudgetTest::RunTest(const FString& Parameters)
{
	for (int32 Case = 0; Case < 4; ++Case)
	{
		AbilityApproachTests::FFixture F;
		if (Case == 0) { F.Target->SetActorLocation(FVector(100, 0, 98)); }
		if (Case == 1) { F.Target->SetActorLocation(FVector(330, 0, 98)); }
		if (Case == 2) { F.Settings().MaxDuration = 0.05f; }
		if (Case == 3) { F.Settings().MaxSpeed = -1; }
		auto* Task = F.Start();
		if (!TestNotNull(TEXT("Task records refusal"), Task)) { return false; }
		const EAbilityApproachResult Expected[] = { EAbilityApproachResult::Reached, EAbilityApproachResult::OutOfBudget,
			EAbilityApproachResult::InsufficientTime, EAbilityApproachResult::InvalidSettings };
		TestTrue(TEXT("Specific preflight result"), Task->GetApproachStatus().Result == Expected[Case]);
		F.Step(0.1f, Task);
		TestTrue(TEXT("Refusal does not move or backpedal"), F.Source->GetActorLocation().Equals(FVector(0, 0, 98)));
		TestTrue(TEXT("Ordinary swing remains active"), F.Ability->IsActive());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAbilityApproachCollisionTest, "IronicRPG.RPGCore.Targeting.Approach.CollisionAndLedges",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAbilityApproachCollisionTest::RunTest(const FString& Parameters)
{
	for (int32 Case = 0; Case < 3; ++Case)
	{
		AbilityApproachTests::FFixture F;
		ABaseCharacter* Blocker = nullptr;
		if (Case == 0) { F.Box(FVector(100, 0, 100), FVector(10, 200, 200)); }
		if (Case == 1) { Blocker = F.Spawn<ABaseCharacter>(FVector(140, 0, 98)); }
		if (Case == 2) { F.Floor->SetBoxExtent(FVector(80, 2000, 25)); }
		auto* Task = F.Start();
		if (!TestNotNull(TEXT("Collision task exists"), Task)) { return false; }
		TestEqual(TEXT("Eligible initial advance"), int32(Task->GetApproachStatus().Result), int32(EAbilityApproachResult::Active));
		for (int32 I = 0; I < 12; ++I) { F.Step(0.016f, Task); }
		TestTrue(TEXT("Never crosses obstacle or unsupported floor"), F.Source->GetActorLocation().X <= 80.1);
		TestTrue(TEXT("Stops before reaching target"), Task->GetApproachStatus().Result != EAbilityApproachResult::Active
			&& Task->GetApproachStatus().Result != EAbilityApproachResult::Reached);
		if (Blocker) { TestEqual(TEXT("Does not push blocking character"), Blocker->GetActorLocation().X, 140.0); }
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAbilityApproachGroundTest, "IronicRPG.RPGCore.Targeting.Approach.GroundEligibility",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAbilityApproachGroundTest::RunTest(const FString& Parameters)
{
	for (int32 Case = 0; Case < 4; ++Case)
	{
		AbilityApproachTests::FFixture F;
		if (Case == 0)
		{
			F.Source->AddActorWorldOffset(FVector(0, 0, 25));
			F.Target->AddActorWorldOffset(FVector(0, 0, 25));
		}
		if (Case == 1) { F.Floor->SetMobility(EComponentMobility::Movable); }
		if (Case == 2) { F.Movement->SetMovementMode(MOVE_Falling); }
		if (Case == 3) { F.Controller->UnPossess(); }
		const FVector Before = F.Source->GetActorLocation();
		auto* Task = F.Start();
		if (!TestNotNull(TEXT("Ground refusal captured"), Task)) { return false; }
		TestTrue(TEXT("Unsafe or unsupported ground refused"), Task->GetApproachStatus().Result == EAbilityApproachResult::UnsafeGround
			|| Task->GetApproachStatus().Result == EAbilityApproachResult::Unsupported);
		F.Step(0.03f, Task);
		TestTrue(TEXT("No initial air or platform advance"), F.Source->GetActorLocation().Equals(Before));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAbilityApproachLockTest, "IronicRPG.RPGCore.Targeting.Approach.ExternalLocksAndModes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAbilityApproachLockTest::RunTest(const FString& Parameters)
{
	for (int32 Case = 0; Case < 3; ++Case)
	{
		AbilityApproachTests::FFixture F;
		auto* Task = F.Start();
		if (!TestNotNull(TEXT("Active task"), Task)) { return false; }
		TestEqual(TEXT("Eligible initial advance"), int32(Task->GetApproachStatus().Result), int32(EAbilityApproachResult::Active));
		F.Step(0.02f, Task);
		const FVector Before = F.Source->GetActorLocation();
		auto* OtherSource = NewObject<UBoxComponent>(F.Source);
		FGuid OtherLock;
		if (Case == 0) { F.Movement->AcquireCastingMovementLock(OtherSource, OtherLock); }
		if (Case == 1) { F.Movement->SetMovementMode(MOVE_None); }
		if (Case == 2) { F.Movement->SetMovementMode(MOVE_Falling); }
		F.Step(0.03f, Task);
		TestTrue(TEXT("External authority stops movement immediately"), F.Source->GetActorLocation().Equals(Before));
		TestTrue(TEXT("Ownership loss reported"), Task->GetApproachStatus().Result == EAbilityApproachResult::OwnershipLost);
		if (Case == 0) { F.Movement->ReleaseCastingMovementLock(OtherSource, OtherLock); }
		F.Step(0.03f, Task);
		TestTrue(TEXT("Removed blocker cannot restart old approach"), F.Source->GetActorLocation().Equals(Before));
		F.Ability->Finish();
		const EMovementMode Expected[] = { MOVE_Walking, MOVE_None, MOVE_Falling };
		TestTrue(TEXT("Latest external mode restored"), F.Movement->MovementMode == Expected[Case]);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAbilityApproachLifecycleTest, "IronicRPG.RPGCore.Targeting.Approach.NotifyAndReactivation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAbilityApproachLifecycleTest::RunTest(const FString& Parameters)
{
	AbilityApproachTests::FFixture F;
	auto* Task = F.Start();
	if (!TestNotNull(TEXT("First activation"), Task)) { return false; }
	TestEqual(TEXT("Eligible initial advance"), int32(Task->GetApproachStatus().Result), int32(EAbilityApproachResult::Active));
	auto* Notify = NewObject<UAnimNotify_TriggerEffect>(F.Ability);
	Notify->EffectTag = FGameplayTag::RequestGameplayTag(TEXT("Input.NormalAttack"));
	FGameplayEventData Event;
	Event.OptionalObject = Notify;
	F.ASC->HandleGameplayEvent(Ability_TriggerEffect_Start, &Event);
	F.Step(0.03f, Task);
	TestEqual(TEXT("Notify before movement tick prevents advance"), F.Source->GetActorLocation().X, 0.0);
	TestNull(TEXT("Repeated start cannot replenish budget"), F.Ability->StartActionTargetApproach());
	F.Ability->Finish();
	auto* Next = F.Start();
	if (!TestNotNull(TEXT("New activation gets new attempt"), Next)) { return false; }
	Task->EndTask();
	F.Step(0.02f, Next);
	TestTrue(TEXT("Late old cleanup cannot revoke new handle"), F.Source->GetActorLocation().X > 0);
	F.Ability->Finish();
	const FVector Before = F.Source->GetActorLocation();
	F.Step(0.03f, Next);
	TestEqual(TEXT("No queued horizontal displacement after GA end"), F.Source->GetActorLocation().X, Before.X);
	F.Settings().StopEventTag = FGameplayTag::RequestGameplayTag(TEXT("Input.NormalAttack"));
	auto* EarlyStop = F.Start();
	if (!TestNotNull(TEXT("Optional stop event activation"), EarlyStop)) { return false; }
	TestEqual(TEXT("Optional stop begins active"), int32(EarlyStop->GetApproachStatus().Result), int32(EAbilityApproachResult::Active));
	FGameplayEventData StopEvent;
	F.ASC->HandleGameplayEvent(F.Settings().StopEventTag, &StopEvent);
	const FVector StopPosition = F.Source->GetActorLocation();
	F.Step(0.03f, EarlyStop);
	TestTrue(TEXT("Optional event stops before the next component tick"), F.Source->GetActorLocation().Equals(StopPosition));
	TestTrue(TEXT("Optional stop result"), EarlyStop->GetApproachStatus().Result == EAbilityApproachResult::Stopped);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAbilityApproachTargetTest, "IronicRPG.RPGCore.Targeting.Approach.TargetInvalidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAbilityApproachTargetTest::RunTest(const FString& Parameters)
{
	for (int32 Case = 0; Case < 3; ++Case)
	{
		AbilityApproachTests::FFixture F;
		auto* Task = F.Start();
		if (!TestNotNull(TEXT("Target task active"), Task)) { return false; }
		TestEqual(TEXT("Eligible initial advance"), int32(Task->GetApproachStatus().Result), int32(EAbilityApproachResult::Active));
		F.Step(0.02f, Task);
		const FVector Before = F.Source->GetActorLocation();
		if (Case == 0) { F.Target->AddActorWorldOffset(FVector(0, 60, 0)); }
		if (Case == 1) { F.Target->Destroy(); }
		if (Case == 2)
		{
			F.Target->FindComponentByClass<URPGAbilitySystemComponent>()
				->AddLooseGameplayTag(FGameplayTag::RequestGameplayTag(TEXT("Character.State.Dying")));
		}
		F.Step(0.03f, Task);
		TestTrue(TEXT("Invalid target has no following step"), F.Source->GetActorLocation().Equals(Before));
		TestTrue(TEXT("Target invalid result"), Task->GetApproachStatus().Result == EAbilityApproachResult::TargetInvalid);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAbilityApproachControlTest, "IronicRPG.RPGCore.Targeting.Approach.ControlAndAvatarChanges",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAbilityApproachControlTest::RunTest(const FString& Parameters)
{
	for (int32 Case = 0; Case < 5; ++Case)
	{
		AbilityApproachTests::FFixture F;
		auto* Task = F.Start();
		if (!TestNotNull(TEXT("Controlled task starts"), Task)) { return false; }
		TestEqual(TEXT("Eligible initial advance"), int32(Task->GetApproachStatus().Result), int32(EAbilityApproachResult::Active));
		const FVector Before = F.Source->GetActorLocation();
		if (Case == 0) { F.Controller->UnPossess(); }
		if (Case == 1) { F.ASC->InitAbilityActorInfo(F.Source, F.Target); }
		if (Case == 2) { F.Movement->SetComponentTickEnabled(false); }
		if (Case == 3) { F.ASC->AddLooseGameplayTag(FGameplayTag::RequestGameplayTag(TEXT("Character.State.Dying"))); }
		if (Case == 4)
		{
			TSharedPtr<FRootMotionSource_ConstantForce> Motion = MakeShared<FRootMotionSource_ConstantForce>();
			Motion->InstanceName = TEXT("ApproachCompetingMotion");
			Motion->Duration = 0.5f;
			Motion->Force = FVector(100, 0, 0);
			F.Movement->ApplyRootMotionSource(Motion);
		}
		F.Step(0.03f, Task);
		TestTrue(TEXT("Old avatar cannot move after ownership change"), F.Source->GetActorLocation().Equals(Before));
		TestTrue(TEXT("Ownership loss or competing motion ends task"), Task->GetApproachStatus().Result ==
			(Case == 4 ? EAbilityApproachResult::Unsupported : EAbilityApproachResult::OwnershipLost));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAbilityApproachTimestepTest, "IronicRPG.RPGCore.Targeting.Approach.TimestepAndLiveTargetBudget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAbilityApproachTimestepTest::RunTest(const FString& Parameters)
{
	for (float Delta : { 1.0f / 15, 1.0f / 30, 1.0f / 60, 1.0f })
	{
		AbilityApproachTests::FFixture F;
		auto* Task = F.Start();
		if (!TestNotNull(TEXT("Timestep task starts"), Task)) { return false; }
		TestEqual(TEXT("Eligible initial advance"), int32(Task->GetApproachStatus().Result), int32(EAbilityApproachResult::Active));
		for (int32 I = 0; I < 12; ++I) { F.Step(Delta, Task); }
		TestTrue(TEXT("Low FPS cannot exceed total path"), Task->GetApproachStatus().TravelDistance <= 150.01f);
		TestTrue(TEXT("Window always ends"), Task->GetApproachStatus().Result != EAbilityApproachResult::Active);
		TestTrue(TEXT("Never penetrates desired spacing"), F.Source->GetActorLocation().X <= 146.01);
	}
	AbilityApproachTests::FFixture F;
	auto* Task = F.Start();
	if (!TestNotNull(TEXT("Moving target starts"), Task)) { return false; }
	TestEqual(TEXT("Eligible initial advance"), int32(Task->GetApproachStatus().Result), int32(EAbilityApproachResult::Active));
	for (int32 I = 0; I < 10; ++I)
	{
		F.Target->AddActorWorldOffset(FVector(4, 0, 0));
		F.Step(0.016f, Task);
	}
	TestTrue(TEXT("Retreat cannot refill travel"), Task->GetApproachStatus().TravelDistance <= 150.01f);
	TestTrue(TEXT("Retreat cannot extend deadline"), Task->GetApproachStatus().Result != EAbilityApproachResult::Active);
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAbilityApproachComboPhaseTest, "IronicRPG.RPGCore.Targeting.Approach.ComboPhaseWindows",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAbilityApproachComboPhaseTest::RunTest(const FString& Parameters)
{
	AbilityApproachTests::FFixture F;
	TestTrue(TEXT("One GAS activation starts the whole combo"), F.ASC->TryActivateAbility(F.Spec));
	auto* First = UAbilityTask_PlayPhaseAndWait::PlayPhaseAndWaitProxy(F.Ability, NAME_None, 0);
	auto* FirstApproach = FApproachPhaseTestAccess::Start(First, *F.Ability);
	if (!TestNotNull(TEXT("First phase opens approach"), FirstApproach)) { First->EndTask(); return false; }
	for (int32 I = 0; I < 10; ++I) { F.Step(0.016f, FirstApproach); }
	TestTrue(TEXT("The first strike reaches the target"), FirstApproach->GetApproachStatus().Result == EAbilityApproachResult::Reached);
	First->EndTask();
	TestTrue(TEXT("Phase handoff retains the same activation"), F.Ability->IsActive());
	F.Target->AddActorWorldOffset(FVector(80, 0, 0));
	const FVector BeforeSecond = F.Source->GetActorLocation();
	auto* Second = UAbilityTask_PlayPhaseAndWait::PlayPhaseAndWaitProxy(F.Ability, NAME_None, 1);
	auto* SecondApproach = FApproachPhaseTestAccess::Start(Second, *F.Ability);
	if (!TestNotNull(TEXT("The next combo phase opens its own bounded approach"), SecondApproach)) { Second->EndTask(); return false; }
	TestTrue(TEXT("Second phase begins a fresh movement window"), SecondApproach->GetApproachStatus().Result == EAbilityApproachResult::Active);
	TestEqual(TEXT("Repeated phase entry is idempotent"), FApproachPhaseTestAccess::Start(Second, *F.Ability), SecondApproach);
	TestNull(TEXT("Repeated Start cannot refill this phase's budget"), F.Ability->StartActionTargetApproach());
	First->EndTask();
	FirstApproach->EndTask();
	for (int32 I = 0; I < 10; ++I) { F.Step(0.016f, SecondApproach); }
	TestTrue(TEXT("The second strike corrects position toward the retreating target"), F.Source->GetActorLocation().X > BeforeSecond.X + 70);
	TestTrue(TEXT("Each strike retains its configured travel cap"), SecondApproach->GetApproachStatus().TravelDistance <= F.Settings().MaxTravelDistance);
	TestTrue(TEXT("The original target remains selected across phases"), F.Ability->GetActionTarget() == F.Target);
	Second->EndTask();
	F.Ability->Finish();
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAbilityApproachComboNotifyTest, "IronicRPG.RPGCore.Targeting.Approach.ComboNotifyAndLateCleanup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAbilityApproachComboNotifyTest::RunTest(const FString& Parameters)
{
	AbilityApproachTests::FFixture F;
	auto* AimSettings = FindFProperty<FStructProperty>(UAbilityAsset::StaticClass(), TEXT("AimAssistSettings"))
		->ContainerPtrToValuePtr<FAbilityAimAssistSettings>(F.Asset);
	AimSettings->bEnabled = true;
	F.ASC->TryActivateAbility(F.Spec);
	auto* Notify = NewObject<UAnimNotify_TriggerEffect>(F.Ability);
	Notify->EffectTag = FGameplayTag::RequestGameplayTag(TEXT("Input.NormalAttack"));
	FGameplayEventData Event;
	Event.OptionalObject = Notify;
	UAbilityTask_PlayPhaseAndWait* Previous = nullptr;
	for (int32 Index = 0; Index < 3; ++Index)
	{
		F.Target->SetActorLocation(F.Source->GetActorLocation() + FVector(220, 20, 0));
		auto* Phase = UAbilityTask_PlayPhaseAndWait::PlayPhaseAndWaitProxy(F.Ability, NAME_None, Index);
		auto* Approach = FApproachPhaseTestAccess::Start(Phase, *F.Ability);
		if (!TestNotNull(TEXT("Each combo strike receives its own movement window"), Approach))
		{
			Phase->EndTask();
			if (Previous) { Previous->EndTask(); }
			return false;
		}
		auto* Aim = FApproachPhaseTestAccess::Aim(Phase);
		if (!TestNotNull(TEXT("Angular assistance also starts for every phase"), Aim)) { Phase->EndTask(); return false; }
		if (Previous) { Previous->EndTask(); }
		const FVector Before = F.Source->GetActorLocation();
		Aim->TickTask(0.02f);
		F.Step(0.02f, Approach);
		TestTrue(TEXT("Old phase cleanup cannot stop the next strike's movement"), FVector::Dist2D(Before, F.Source->GetActorLocation()) > 10);
		TestTrue(TEXT("The new aim window corrects toward the target"), F.Source->GetActorRotation().Yaw > 0.1f);
		F.ASC->HandleGameplayEvent(Ability_TriggerEffect_Start, &Event);
		const FVector AtHit = F.Source->GetActorLocation();
		F.Step(0.03f, Approach);
		TestTrue(TEXT("Each strike's hit event closes movement before the next component tick"), F.Source->GetActorLocation().Equals(AtHit));
		TestTrue(TEXT("Hit stop is recorded for this phase"), Approach->GetApproachStatus().Result == EAbilityApproachResult::Stopped);
		TestNull(TEXT("Repeated Start after hit cannot reopen the same strike"), F.Ability->StartActionTargetApproach());
		Previous = Phase;
	}
	Previous->EndTask();
	F.Ability->Finish();
	TestTrue(TEXT("The entire combo keeps and finally releases the original casting lock"), F.Movement->MovementMode == MOVE_Walking);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayerViewApproachTest, "IronicRPG.RPGCore.Targeting.PlayerView.ApproachRetainsMotionLimits",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPlayerViewApproachTest::RunTest(const FString& Parameters)
{
	for (int32 Case = 0; Case < 2; ++Case)
	{
		AbilityApproachTests::FFixture F;
		F.Profile->HalfAngle = 1.0f;
		F.Target->SetActorLocation(Case == 0 ? FVector(240, 120, 98) : FVector(0, 260, 98));
		FPlayerSoftTargetingSettings PolicyValue;
		auto* Policy = &PolicyValue;
		Policy->bPreferCameraLineOfSight = false;
		F.Source->BuildContext = [&F, Policy]()
		{
			FCombatTargetingContext Context;
			Context.SourceActor = F.Source;
			Context.QueryOrigin = F.Source->GetActorLocation();
			Context.ExplicitCandidates = { F.Target };
			Context.bUsePlayerView = true;
			Context.PlayerSettings = *Policy;
			Context.View.bValid = true;
			Context.View.Origin = F.Source->GetActorLocation() - FVector(100, 0, 0);
			const FRotator Rotation = (F.Target->GetActorLocation() - Context.View.Origin).Rotation();
			const FMatrix Axes(FPlane(0, 0, 1, 0), FPlane(1, 0, 0, 0), FPlane(0, 1, 0, 0), FPlane(0, 0, 0, 1));
			Context.View.ViewProjection = FTranslationMatrix(-Context.View.Origin) * FInverseRotationMatrix(Rotation) * Axes
				* FReversedZPerspectiveMatrix(PI / 4.0f, 1.0f, 1.0f, 1.0f);
			return Context;
		};
		auto* Task = F.Start();
		if (!TestNotNull(TEXT("View-selected target can request approach outside old cone"), Task)) { return false; }
		TestTrue(TEXT("Camera selection captured"), F.Ability->GetActionTarget() == F.Target);
		if (Case == 0)
		{
			TestTrue(TEXT("Approach accepts legal motion angle"), Task->GetApproachStatus().Result == EAbilityApproachResult::Active);
			F.Source->BuildContext = []() { return FCombatTargetingContext(); };
			for (int32 I = 0; I < 10; ++I) { F.Step(0.016f, Task); }
			TestTrue(TEXT("Captured target still approached after camera context changes"), F.Source->GetActorLocation().Size2D() > 100.0);
			TestTrue(TEXT("Approach remains bounded"), Task->GetApproachStatus().TravelDistance <= F.Settings().MaxTravelDistance + 0.01f);
		}
		else
		{
			TestTrue(TEXT("Camera selection does not bypass MaxStartAngle"), Task->GetApproachStatus().Result == EAbilityApproachResult::TargetInvalid);
			TestTrue(TEXT("Rejected angle never moves character"), F.Source->GetActorLocation().Equals(FVector(0, 0, 98)));
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayerContactPhaseLifetime, "IronicRPG.RPGCore.Targeting.Contact.PhaseLifetime",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPlayerContactPhaseLifetime::RunTest(const FString& Parameters)
{
	AbilityApproachTests::FFixture F;
	int32 Begins = 0, Ends = 0;
	auto* Signals = F.World->GetSubsystem<UCombatSignalSubsystem>();
	const auto Listener = Signals->OnMeleeContactWindow.AddLambda([&](const FMeleeContactWindow& Window)
	{
		if (Window.bEnded) { ++Ends; } else { ++Begins; }
	});
	F.ASC->TryActivateAbility(F.Spec);
	auto* Phase = UAbilityTask_PlayPhaseAndWait::PlayPhaseAndWaitProxy(F.Ability, NAME_None, 0);
	auto* Approach = FApproachPhaseTestAccess::Start(Phase, *F.Ability);
	auto* Contact = FApproachPhaseTestAccess::Contact(Phase);
	if (!TestNotNull(TEXT("Valid player phase opens contact window"), Contact)) { return false; }
	for (int32 I = 0; I < 10; ++I) { F.Step(0.016f, Approach); }
	TestTrue(TEXT("Position adjustment reaches the target"), Approach->GetApproachStatus().Result == EAbilityApproachResult::Reached);
	TestTrue(TEXT("Remaining windup still has contact protection after approach ends"), Contact->GetState() == EGameplayTaskState::Active);
	FApproachPhaseTestAccess::Start(Phase, *F.Ability);
	TestEqual(TEXT("Repeated phase start cannot refill contact duration"), Begins, 1);
	TestNull(TEXT("Manual repeat cannot refill contact duration"), F.Ability->StartActionTargetContact());
	Phase->EndTask();
	TestEqual(TEXT("Phase cleanup releases once"), Ends, 1);
	auto* Next = UAbilityTask_PlayPhaseAndWait::PlayPhaseAndWaitProxy(F.Ability, NAME_None, 1);
	FApproachPhaseTestAccess::Start(Next, *F.Ability);
	auto* NextContact = FApproachPhaseTestAccess::Contact(Next);
	Phase->EndTask();
	TestTrue(TEXT("Old phase cleanup cannot close next window"), NextContact && NextContact->GetState() == EGameplayTaskState::Active);
	TestEqual(TEXT("New phase creates its own window"), Begins, 2);
	F.Ability->Finish();
	TestEqual(TEXT("GA cancellation releases next window"), Ends, 2);
	Next->EndTask();
	Signals->OnMeleeContactWindow.Remove(Listener);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayerContactInvalidation, "IronicRPG.RPGCore.Targeting.Contact.InvalidationAndOptOut",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPlayerContactInvalidation::RunTest(const FString& Parameters)
{
	for (int32 Case = 0; Case < 6; ++Case)
	{
		AbilityApproachTests::FFixture F;
		if (Case == 4) { F.Settings().bCoordinateMeleeContact = false; }
		if (Case == 5) { F.Settings().bEnabled = false; }
		F.ASC->TryActivateAbility(F.Spec);
		auto* Phase = UAbilityTask_PlayPhaseAndWait::PlayPhaseAndWaitProxy(F.Ability, NAME_None, 0);
		FApproachPhaseTestAccess::Start(Phase, *F.Ability);
		auto* Contact = FApproachPhaseTestAccess::Contact(Phase);
		if (Case >= 4) { TestNull(TEXT("Only opted-in approach abilities open contact"), Contact); Phase->EndTask(); continue; }
		if (!TestNotNull(TEXT("Player contact task starts"), Contact)) { return false; }
		if (Case == 0) { F.Controller->UnPossess(); }
		if (Case == 1) { F.ASC->InitAbilityActorInfo(F.Source, F.Target); }
		if (Case == 2)
		{
			F.Target->FindComponentByClass<URPGAbilitySystemComponent>()->AddLooseGameplayTag(
				FGameplayTag::RequestGameplayTag(TEXT("Character.State.Dying")));
		}
		Contact->TickTask(Case == 3 ? 1.1f : 0.01f);
		TestTrue(TEXT("Control, avatar, target loss or deadline closes the window"), Contact->GetState() == EGameplayTaskState::Finished);
		Phase->EndTask();
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayerContactHitEnd, "IronicRPG.RPGCore.Targeting.Contact.HitWindowEnd",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPlayerContactHitEnd::RunTest(const FString& Parameters)
{
	AbilityApproachTests::FFixture F;
	F.ASC->TryActivateAbility(F.Spec);
	auto* Phase = UAbilityTask_PlayPhaseAndWait::PlayPhaseAndWaitProxy(F.Ability, NAME_None, 0);
	FApproachPhaseTestAccess::Start(Phase, *F.Ability);
	auto* Contact = FApproachPhaseTestAccess::Contact(Phase);
	if (!TestNotNull(TEXT("Phase contact starts"), Contact)) { return false; }
	auto* Specs = FindFProperty<FArrayProperty>(URPGGameplayAbility::StaticClass(), TEXT("EffectSpecs"))
		->ContainerPtrToValuePtr<TArray<FAbilityEffectSpec>>(F.Ability);
	FAbilityEffectSpec Spec;
	Spec.EffectTag = FGameplayTag::RequestGameplayTag(TEXT("Input.NormalAttack"));
	Spec.TargetResolver = NewObject<UAbilityTargetResolver>(F.Ability);
	Specs->Add(Spec);
	auto* Notify = NewObject<UAnimNotifyState_TriggerEffect>(F.Ability);
	Notify->EffectTag = Spec.EffectTag;
	FGameplayEventData Event;
	Event.OptionalObject = Notify;
	auto* OldNotify = NewObject<UAnimNotifyState_TriggerEffect>(F.Ability);
	OldNotify->EffectTag = Spec.EffectTag;
	FGameplayEventData OldEnd;
	OldEnd.OptionalObject = OldNotify;
	F.ASC->HandleGameplayEvent(Ability_TriggerEffect_End, &OldEnd);
	TestTrue(TEXT("Late old notify end cannot close an unstarted phase hit window"), Contact->GetState() == EGameplayTaskState::Active);
	F.ASC->HandleGameplayEvent(Ability_TriggerEffect_Start, &Event);
	TestTrue(TEXT("Hit begin stops approach but retains the bounded contact window"), Contact->GetState() == EGameplayTaskState::Active);
	F.ASC->HandleGameplayEvent(Ability_TriggerEffect_End, &Event);
	TestTrue(TEXT("Matching hit-window end releases contact"), Contact->GetState() == EGameplayTaskState::Finished);
	Phase->EndTask();
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAbilityApproachFullAngleTest, "IronicRPG.RPGCore.Targeting.Approach.FullAngleAuthoring",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAbilityApproachFullAngleTest::RunTest(const FString& Parameters)
{
	FAbilityApproachAssistSettings Settings;
	Settings.MaxStartAngle = 180.0f;
	TestTrue(TEXT("Exactly 180 degrees is a valid authored approach angle"), Settings.IsConfigurationValid());
	Settings.MaxStartAngle = 180.1f;
	TestFalse(TEXT("Angles above 180 remain invalid"), Settings.IsConfigurationValid());
	Settings.MaxStartAngle = -0.1f;
	TestFalse(TEXT("Negative angles remain invalid"), Settings.IsConfigurationValid());
	const FProperty* AngleProperty = FindFProperty<FProperty>(FAbilityApproachAssistSettings::StaticStruct(), TEXT("MaxStartAngle"));
	TestEqual(TEXT("Editor exposes the full native supported range"), AngleProperty->GetMetaData(TEXT("ClampMax")), FString(TEXT("180")));
	struct FCase { float TargetYaw; float MaxAngle; float SourceYaw = 0.0f; };
	for (const FCase& Case : { FCase{180, 180}, FCase{-180, 180}, FCase{135, 180}, FCase{180, 180, 37},
		FCase{-180, 180, -61}, FCase{180, 179}, FCase{135, 90} })
	{
		AbilityApproachTests::FFixture F;
		F.Settings().MaxStartAngle = Case.MaxAngle;
		F.Profile->HalfAngle = 1.0f;
		const FVector Start = F.Source->GetActorLocation();
		F.Source->SetActorRotation(FRotator(0, Case.SourceYaw, 0));
		F.Target->SetActorLocation(Start + FRotator(0, Case.SourceYaw + Case.TargetYaw, 0).Vector() * 260.0f);
		F.Source->BuildContext = [&F]()
		{
			FCombatTargetingContext Context;
			Context.SourceActor = F.Source;
			Context.QueryOrigin = F.Source->GetActorLocation();
			Context.AimDirection = F.Source->GetActorForwardVector();
			Context.ExplicitCandidates = { F.Target };
			Context.bUsePlayerView = true;
			Context.PlayerSettings.bUseActorFacing = false;
			return Context;
		};
		auto* Task = F.Start();
		if (!TestNotNull(TEXT("Player approach creates a result task"), Task)) { return false; }
		TestTrue(TEXT("Player captures the target outside the legacy acquisition cone"), F.Ability->GetActionTarget() == F.Target);
		const bool bAllowed = FMath::Abs(Case.TargetYaw) <= Case.MaxAngle;
		TestTrue(TEXT("Only the authored approach angle decides the initial motion gate"),
			Task->GetApproachStatus().Result == (bAllowed ? EAbilityApproachResult::Active : EAbilityApproachResult::TargetInvalid));
		for (int32 I = 0; I < 12; ++I) { F.Step(0.016f, Task); }
		if (bAllowed)
		{
			TestTrue(TEXT("Side and directly behind targets can be reached at 180 degrees"), Task->GetApproachStatus().Result == EAbilityApproachResult::Reached);
			TestTrue(TEXT("Approach uses real bounded capsule movement"), FVector::Dist2D(Start, F.Source->GetActorLocation()) > 100.0);
			TestTrue(TEXT("Full angle support preserves the travel budget"), Task->GetApproachStatus().TravelDistance <= F.Settings().MaxTravelDistance);
		}
		else
		{
			TestTrue(TEXT("Smaller authored angles still reject motion"), F.Source->GetActorLocation().Equals(Start));
		}
		TestTrue(TEXT("Full angle support keeps the casting lock"), F.Movement->MovementMode == MOVE_None);
	}
	return true;
}

#endif
