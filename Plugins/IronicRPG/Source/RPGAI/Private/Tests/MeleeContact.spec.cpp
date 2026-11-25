// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "StateTree/MeleeContactSubsystem.h"
#include "StateTree/StrafeGeometry.h"
#include "StateTree/StrafeLocalSteering.h"
#include "AIController.h"
#include "Tests/MeleeAttackTestTypes.h"
#include "Targeting/AbilityTask_MeleeContactWindow.h"
#include "Targeting/CombatTargetingProfile.h"
#include "Characters/CombatSignalSubsystem.h"
#include "GameFramework/PlayerController.h"
#include "AbilitySystemComponent.h"
#include "Components/BoxComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "Misc/AutomationTest.h"

namespace
{
	struct FContactWorld
	{
		UWorld* World;
		ACharacter* Attacker;
		ACharacter* Defender;
		AAIController* Controller;
		UMeleeContactSubsystem* Contacts;
		FContactWorld()
		{
			const UWorld::InitializationValues Values = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(true)
				.CreateNavigation(false).CreateAISystem(true).ShouldSimulatePhysics(false).CreateFXSystem(false);
			World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
			GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
			FActorSpawnParameters Spawn;
			Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			Attacker = World->SpawnActor<ACharacter>(FVector(0, 0, 100), FRotator::ZeroRotator, Spawn);
			Defender = World->SpawnActor<ACharacter>(FVector(210, 0, 100), FRotator::ZeroRotator, Spawn);
			Controller = World->SpawnActor<AAIController>(Spawn);
			Controller->Possess(Attacker);
			Contacts = World->GetSubsystem<UMeleeContactSubsystem>();
		}
		~FContactWorld()
		{
			World->DestroyWorld(false);
			GEngine->DestroyWorldContext(World);
		}
		void Advance(float Seconds)
		{
			for (float Remaining = Seconds; Remaining > 0.001f; Remaining -= 0.1f)
			{
				World->Tick(LEVELTICK_TimeOnly, FMath::Min(Remaining, 0.1f));
			}
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactBoundedRetreat, "IronicRPG.RPGAI.MeleeContact.BoundedRetreat",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FContactBoundedRetreat::RunTest(const FString& Parameters)
{
	FContactWorld F;
	FMeleeContactSettings Settings;
	const FVector Origin = F.Defender->GetActorLocation();
	const FGuid Handle = F.Contacts->Begin(F.Attacker, F.Defender, 120);
	TestTrue(TEXT("An admitted approach creates a lease"), Handle.IsValid());
	bool bAngle = false, bDistance = false;
	for (int32 I = 0; I < 600; ++I)
	{
		F.Contacts->Refresh(Handle, false);
		const FMeleeContactConstraint Limit = F.Contacts->Query(F.Defender, Settings);
		const FVector Start = F.Defender->GetActorLocation();
		UE::IronicRPG::Strafe::UpdateCorrection(bAngle, bDistance, FVector::Dist2D(Start, F.Attacker->GetActorLocation()), 0, 220, 400, 20, 8, 20, false);
		const FVector Preferred = UE::IronicRPG::Strafe::Step(Start, F.Attacker->GetActorLocation(), 0, 220, 400, 72, bAngle, bDistance);
		const FVector Goal = Limit.LimitGoal(Start, Preferred);
		F.Defender->SetActorLocation(Start + (Goal - Start).GetSafeNormal2D() * FMath::Min(9.0f, float(FVector::Dist2D(Start, Goal))));
		const float Gap = FVector::Dist2D(F.Attacker->GetActorLocation(), F.Defender->GetActorLocation());
		if (Gap > 120) { F.Attacker->AddActorWorldOffset(FVector(FMath::Min(22.5f, Gap - 120), 0, 0)); }
		F.World->Tick(LEVELTICK_TimeOnly, 0.05f);
	}
	TestTrue(TEXT("Chasing does not renew the defender's world-space retreat budget"), FVector::Dist2D(Origin, F.Defender->GetActorLocation()) <= 60.1f);
	TestTrue(TEXT("The short-range attacker reaches its real start range"), FVector::Dist2D(F.Attacker->GetActorLocation(), F.Defender->GetActorLocation()) <= 120.1f);
	TestTrue(TEXT("Contact latches instead of restarting ordinary retreat"), F.Contacts->Query(F.Defender, Settings).bHolding);
	TestFalse(TEXT("A far incoming action does not affect an unrelated character"), F.Contacts->Query(F.Attacker, Settings).bActive);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactRelease, "IronicRPG.RPGAI.MeleeContact.ReleaseAndRecovery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FContactRelease::RunTest(const FString& Parameters)
{
	FContactWorld F;
	FMeleeContactSettings Settings;
	FGuid First = F.Contacts->Begin(F.Attacker, F.Defender, 120);
	const FVector Origin = F.Contacts->Query(F.Defender, Settings).Origin;
	F.Defender->AddActorWorldOffset(FVector(50, 0, 0));
	F.Contacts->End(First);
	TestTrue(TEXT("Releasing the attack retains a brief contact hold"), F.Contacts->Query(F.Defender, Settings).bHolding);
	F.Advance(0.4f);
	const FMeleeContactConstraint Recovery = F.Contacts->Query(F.Defender, Settings);
	TestFalse(TEXT("Contact releases after the grace interval"), Recovery.bActive);
	TestTrue(TEXT("Ordinary spacing resumes through recovery"), Recovery.bRecovering);
	const FGuid Second = F.Contacts->Begin(F.Attacker, F.Defender, 120);
	TestEqual(TEXT("A retry during recovery does not reset the retreat anchor"), F.Contacts->Query(F.Defender, Settings).Origin, Origin);
	F.Contacts->End(First);
	TestTrue(TEXT("An old handle cannot release a newer attack"), F.Contacts->Refresh(Second, true));
	TestTrue(TEXT("Actual ability execution holds ordinary positioning"), F.Contacts->Query(F.Defender, Settings).bHolding);
	F.Contacts->End(Second);
	F.Advance(2.5f);
	TestFalse(TEXT("Recovery has a bounded lifetime"), F.Contacts->Query(F.Defender, Settings).bRecovering);
	TestTrue(TEXT("A new encounter can acquire a fresh anchor"), F.Contacts->Begin(F.Attacker, F.Defender, 120).IsValid());
	TestEqual(TEXT("The new anchor follows the defender after recovery"), F.Contacts->Query(F.Defender, Settings).Origin, F.Defender->GetActorLocation());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactInvalidation, "IronicRPG.RPGAI.MeleeContact.InvalidationAndIsolation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FContactInvalidation::RunTest(const FString& Parameters)
{
	for (int32 Case = 0; Case < 6; ++Case)
	{
		FContactWorld F;
		FMeleeContactSettings Settings;
		const FGuid Handle = F.Contacts->Begin(F.Attacker, F.Defender, 120);
		TestTrue(TEXT("Pressure is initially active"), F.Contacts->Query(F.Defender, Settings).bActive);
		if (Case == 0) { F.Controller->UnPossess(); }
		if (Case == 1) { F.Attacker->Destroy(); }
		if (Case == 2) { F.Contacts->End(Handle); }
		if (Case == 3) { F.Advance(0.8f); }
		if (Case == 4)
		{
			UAbilitySystemComponent* ASC = NewObject<UAbilitySystemComponent>(F.Attacker);
			F.Attacker->AddInstanceComponent(ASC);
			ASC->RegisterComponent();
			ASC->AddLooseGameplayTag(FGameplayTag::RequestGameplayTag(TEXT("Character.State.Dying")));
		}
		if (Case == 5) { F.Defender->Destroy(); }
		TestFalse(TEXT("A stale source cannot refresh its lease"), F.Contacts->Refresh(Handle, true));
		F.Advance(0.4f);
		TestFalse(TEXT("No source can strand ordinary movement"), F.Contacts->Query(F.Defender, Settings).bActive);
	}
	FContactWorld F;
	FMeleeContactSettings Settings;
	F.Attacker->SetActorLocation(FVector(-500, 0, 100));
	F.Contacts->Begin(F.Attacker, F.Defender, 120);
	TestFalse(TEXT("Distant attackers do not suppress strafe"), F.Contacts->Query(F.Defender, Settings).bActive);
	F.Attacker->SetActorLocation(FVector(0, 0, 100));
	Settings.bEnabled = false;
	TestFalse(TEXT("The defender can opt out of coordination"), F.Contacts->Query(F.Defender, Settings).bActive);
	Settings.bEnabled = true;
	AActor* Wall = F.World->SpawnActor<AActor>();
	UBoxComponent* Box = NewObject<UBoxComponent>(Wall);
	Wall->SetRootComponent(Box);
	Box->SetBoxExtent(FVector(10, 100, 100));
	Box->SetCollisionProfileName(TEXT("BlockAll"));
	Box->RegisterComponent();
	Wall->SetActorLocation(FVector(100, 0, 100));
	TestFalse(TEXT("Pressure cannot hold a defender through a wall"), F.Contacts->Query(F.Defender, Settings).bActive);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactAvoidance, "IronicRPG.RPGAI.MeleeContact.AvoidanceCannotRenewBudget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FContactAvoidance::RunTest(const FString& Parameters)
{
	FContactWorld F;
	FMeleeContactSettings Settings;
	Settings.MaxRetreatDistance = 10;
	F.Contacts->Begin(F.Attacker, F.Defender, 120);
	const FMeleeContactConstraint Limit = F.Contacts->Query(F.Defender, Settings);
	const FVector Start = F.Defender->GetActorLocation();
	const auto Project = [](const FVector& Requested, FVector& Out) { Out = Requested + FVector(100, 0, 0); return true; };
	FVector Goal;
	TestFalse(TEXT("Projected and fallback goals outside the budget are rejected"),
		UE::IronicRPG::Strafe::FindLocalGoal(*F.Defender, *F.Attacker, Start + FVector(10, 0, 0), 104, 72, 20, Project, Goal,
			[&](const FVector& Candidate) { return Limit.AllowsGoal(Start, Candidate); }));
	F.Contacts->Refresh(F.Contacts->Begin(F.Attacker, F.Defender, 120), true);
	TestTrue(TEXT("Multiple incoming attacks share a single contact rather than extending the budget"),
		F.Contacts->Query(F.Defender, Settings).bHolding);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FContactSharedBudget, "IronicRPG.RPGAI.MeleeContact.SharedIncomingBudget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FContactSharedBudget::RunTest(const FString& Parameters)
{
	FContactWorld F;
	FMeleeContactSettings Settings;
	const FGuid First = F.Contacts->Begin(F.Attacker, F.Defender, 120);
	const FVector Origin = F.Contacts->Query(F.Defender, Settings).Origin;
	F.Defender->AddActorWorldOffset(FVector(50, 0, 0));
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ACharacter* Second = F.World->SpawnActor<ACharacter>(FVector(260, 200, 100), FRotator::ZeroRotator, Spawn);
	AAIController* Controller = F.World->SpawnActor<AAIController>(Spawn);
	Controller->Possess(Second);
	const FGuid SecondHandle = F.Contacts->Begin(Second, F.Defender, 120);
	F.Contacts->End(First);
	const FMeleeContactConstraint Limit = F.Contacts->Query(F.Defender, Settings);
	TestTrue(TEXT("The second actual incoming attacker keeps contact active"), Limit.bActive);
	TestEqual(TEXT("Changing incoming attackers does not replenish retreat distance"), Limit.Origin, Origin);
	TestFalse(TEXT("The second attacker cannot expand the defender's budget"), Limit.AllowsGoal(F.Defender->GetActorLocation(), Origin + FVector(80, 0, 0)));
	F.Contacts->Refresh(SecondHandle, true);
	TestTrue(TEXT("An incoming attack can request holding without being the defender's selected target"), F.Contacts->Query(F.Defender, Settings).bHolding);
	F.Contacts->End(SecondHandle);
	F.Advance(0.4f);
	TestFalse(TEXT("Releasing the final attacker releases contact"), F.Contacts->Query(F.Defender, Settings).bActive);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayerContactBridge, "IronicRPG.RPGAI.MeleeContact.PlayerWindowBridge",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPlayerContactBridge::RunTest(const FString& Parameters)
{
	FContactWorld F;
	auto* Player = F.World->SpawnActor<APlayerController>();
	Player->Possess(F.Attacker);
	auto* ASC = NewObject<UMeleeAttackTestASC>(F.Attacker);
	F.Attacker->AddInstanceComponent(ASC);
	ASC->RegisterComponent();
	ASC->InitAbilityActorInfo(F.Attacker, F.Attacker);
	const auto Spec = ASC->GiveAbility(FGameplayAbilitySpec(UMeleeAttackTestAbility::StaticClass(), 1));
	auto* Ability = CastChecked<UMeleeAttackTestAbility>(ASC->FindAbilitySpecFromHandle(Spec)->GetPrimaryInstance());
	ASC->TryActivateAbility(Spec);
	auto* Profile = NewObject<UCombatTargetingProfile>();
	Profile->Relation = ECombatTargetRelation::Any;
	Profile->bRequiresAbilitySystem = false;
	Profile->bRequireLineOfSight = false;
	FAbilityApproachAssistSettings Assist;
	Assist.bEnabled = true;
	auto* Task = UAbilityTask_MeleeContactWindow::Create(Ability, F.Defender, Profile, Assist);
	Task->ReadyForActivation();
	FMeleeContactSettings Settings;
	const auto Initial = F.Contacts->Query(F.Defender, Settings);
	if (!TestTrue(TEXT("Player phase publishes ordinary contact pressure through Core bridge"), Initial.bActive)) { return false; }
	TestFalse(TEXT("Still approaching allows bounded retreat"), Initial.bHolding);
	const FVector Anchor = Initial.Origin;
	F.Attacker->SetActorLocation(F.Defender->GetActorLocation() - FVector(120, 0, 0));
	TestTrue(TEXT("Reaching contact range holds ordinary strafe during remaining windup"), F.Contacts->Query(F.Defender, Settings).bHolding);
	F.Advance(0.31f);
	TestFalse(TEXT("Player holding has an independent time cap"), F.Contacts->Query(F.Defender, Settings).bHolding);
	TestTrue(TEXT("Remaining window retains bounded retreat"), F.Contacts->Query(F.Defender, Settings).bActive);
	Task->EndTask();
	auto* Next = UAbilityTask_MeleeContactWindow::Create(Ability, F.Defender, Profile, Assist);
	Next->ReadyForActivation();
	TestEqual(TEXT("Combo reuses defender anchor"), F.Contacts->Query(F.Defender, Settings).Origin, Anchor);
	TestFalse(TEXT("Combo cannot refill shared player hold budget"), F.Contacts->Query(F.Defender, Settings).bHolding);
	Ability->Finish(true);
	TestFalse(TEXT("Cancellation releases player holding immediately"), F.Contacts->Query(F.Defender, Settings).bHolding);
	return true;
}

namespace PlayerContactTests
{
	struct FFixture : FContactWorld
	{
		UMeleeAttackTestASC* ASC;
		UMeleeAttackTestAbility* Ability;
		UCombatTargetingProfile* Profile;
		APlayerController* Player;
		FAbilityApproachAssistSettings Assist;
		FFixture()
		{
			Player = World->SpawnActor<APlayerController>();
			Player->Possess(Attacker);
			ASC = NewObject<UMeleeAttackTestASC>(Attacker);
			Attacker->AddInstanceComponent(ASC);
			ASC->RegisterComponent();
			ASC->InitAbilityActorInfo(Attacker, Attacker);
			const auto Spec = ASC->GiveAbility(FGameplayAbilitySpec(UMeleeAttackTestAbility::StaticClass(), 1));
			Ability = CastChecked<UMeleeAttackTestAbility>(ASC->FindAbilitySpecFromHandle(Spec)->GetPrimaryInstance());
			ASC->TryActivateAbility(Spec);
			Profile = NewObject<UCombatTargetingProfile>(ASC);
			Profile->Relation = ECombatTargetRelation::Any;
			Profile->bRequiresAbilitySystem = false;
			Profile->bRequireLineOfSight = false;
			Assist.bEnabled = true;
		}
		~FFixture() { ASC->CancelAllAbilities(); }
		UAbilityTask_MeleeContactWindow* Open()
		{
			auto* Task = UAbilityTask_MeleeContactWindow::Create(Ability, Defender, Profile, Assist);
			Task->ReadyForActivation();
			return Task;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayerContactReleaseGuard, "IronicRPG.RPGAI.MeleeContact.PlayerReleaseAndDeadline",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPlayerContactReleaseGuard::RunTest(const FString& Parameters)
{
	for (int32 Case = 0; Case < 5; ++Case)
	{
		PlayerContactTests::FFixture F;
		FMeleeContactSettings Settings;
		F.Attacker->SetActorLocation(F.Defender->GetActorLocation() - FVector(120, 0, 0));
		auto* Task = F.Open();
		TestTrue(TEXT("Player can initially hold ordinary positioning"), F.Contacts->Query(F.Defender, Settings).bHolding);
		if (Case == 0) { Task->EndTask(); }
		if (Case == 1) { F.Advance(1.1f); }
		if (Case == 2) { F.Player->UnPossess(); }
		if (Case == 3) { F.ASC->InitAbilityActorInfo(F.Attacker, F.Defender); }
		if (Case == 4)
		{
			auto* ASC = NewObject<UAbilitySystemComponent>(F.Defender);
			F.Defender->AddInstanceComponent(ASC);
			ASC->RegisterComponent();
			ASC->AddLooseGameplayTag(FGameplayTag::RequestGameplayTag(TEXT("Character.State.Dying")));
		}
		TestFalse(TEXT("End, hard deadline, unpossess, avatar change or death cannot retain holding"),
			F.Contacts->Query(F.Defender, Settings).bHolding);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayerAIContactSharedBudget, "IronicRPG.RPGAI.MeleeContact.PlayerAndAIShareBudget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPlayerAIContactSharedBudget::RunTest(const FString& Parameters)
{
	PlayerContactTests::FFixture F;
	FMeleeContactSettings Settings;
	auto* PlayerTask = F.Open();
	const FVector Anchor = F.Contacts->Query(F.Defender, Settings).Origin;
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	auto* AI = F.World->SpawnActor<AAIController>();
	auto* Other = F.World->SpawnActor<ACharacter>(FVector(-60, 80, 100), FRotator::ZeroRotator, Spawn);
	AI->Possess(Other);
	const FGuid AIHandle = F.Contacts->Begin(Other, F.Defender, 120.0f);
	const auto Mixed = F.Contacts->Query(F.Defender, Settings);
	TestEqual(TEXT("Player and AI retain one defender retreat anchor"), Mixed.Origin, Anchor);
	TestTrue(TEXT("Both sources consume one fixed movement radius"), Mixed.LimitGoal(Anchor, Anchor + FVector(500, 0, 0)).Equals(
		Anchor + FVector(Settings.MaxRetreatDistance, 0, 0), 0.1f));
	PlayerTask->EndTask();
	TestTrue(TEXT("Ending player phase cannot release another AI lease"), F.Contacts->Query(F.Defender, Settings).bActive);
	F.Contacts->Refresh(AIHandle, true);
	TestTrue(TEXT("AI execution keeps its existing holding semantics"), F.Contacts->Query(F.Defender, Settings).bHolding);
	F.Contacts->End(AIHandle);
	return true;
}
#endif
