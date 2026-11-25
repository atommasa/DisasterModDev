// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Subsystems/ActionIntervalSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerState.h"
#include "GameFramework/WorldSettings.h"
#include "Misc/AutomationTest.h"
#include "NativeGameplayTags.h"
#include <limits>

namespace ActionIntervalTests
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Attack, "Test.ActionInterval.Attack");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(HeavyAttack, "Test.ActionInterval.Attack.Heavy");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Interact, "Test.ActionInterval.Interact");

	struct FWorld
	{
		UWorld* World;
		FWorld()
		{
			const auto Values = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(false)
				.CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).CreateFXSystem(false);
			World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
			GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
		}
		~FWorld() { World->DestroyWorld(false); GEngine->DestroyWorldContext(World); }
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FActionIntervalIsolation, "IronicRPG.RPGCore.ActionInterval.IsolationAndAcquisition",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FActionIntervalIsolation::RunTest(const FString& Parameters)
{
	using namespace ActionIntervalTests;
	FWorld Fixture;
	auto* Intervals = Fixture.World->GetSubsystem<UActionIntervalSubsystem>();
	if (!TestNotNull(TEXT("A game world installs the subsystem"), Intervals)) { return false; }
	AActor* A = Fixture.World->SpawnActor<AActor>();
	AActor* B = Fixture.World->SpawnActor<AActor>();
	for (int32 Index = 0; Index < 20; ++Index)
	{
		TestTrue(TEXT("An unused channel can be previewed without consuming it"), Intervals->IsIntervalReady(A, Attack));
	}
	TestTrue(TEXT("The first acquisition starts the interval"), Intervals->TryStartInterval(A, Attack, 2, 2));
	TestFalse(TEXT("A second caller cannot consume the same channel"), Intervals->TryStartInterval(A, Attack, 10, 10));
	TestEqual(TEXT("A rejected acquisition does not extend the interval"), Intervals->GetIntervalRemainingTime(A, Attack), 2.0f);
	TestTrue(TEXT("Another actor has an independent channel"), Intervals->IsIntervalReady(B, Attack));
	TestTrue(TEXT("A noncombat action has its own channel"), Intervals->TryStartInterval(A, Interact, 3, 3));
	TestTrue(TEXT("Child gameplay tags are exact independent keys"), Intervals->IsIntervalReady(A, HeavyAttack));
	TestTrue(TEXT("Reset removes only the selected action"), Intervals->ResetInterval(A, Attack));
	TestFalse(TEXT("The interaction interval remains active"), Intervals->IsIntervalReady(A, Interact));
	TestFalse(TEXT("Repeated reset reports no stored key"), Intervals->ResetInterval(A, Attack));
	TestEqual(TEXT("Reset all removes the actor's remaining channels"), Intervals->ResetAllIntervals(A), 1);
	TestTrue(TEXT("Zero interval allows immediate reuse"), Intervals->TryStartInterval(A, Attack, 0, 0));
	TestTrue(TEXT("Zero interval never blocks a subsequent attempt"), Intervals->IsIntervalReady(A, Attack));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FActionIntervalClock, "IronicRPG.RPGCore.ActionInterval.GameTime",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FActionIntervalClock::RunTest(const FString& Parameters)
{
	using namespace ActionIntervalTests;
	FWorld Fixture;
	auto* Intervals = Fixture.World->GetSubsystem<UActionIntervalSubsystem>();
	AActor* Actor = Fixture.World->SpawnActor<AActor>();
	Intervals->TryStartInterval(Actor, Attack, 2, 2);
	Fixture.World->Tick(LEVELTICK_TimeOnly, 0.2f);
	TestTrue(TEXT("The deadline advances with game time"), FMath::IsNearlyEqual(Intervals->GetIntervalRemainingTime(Actor, Attack), 1.8f, 0.001f));
	Fixture.World->GetWorldSettings()->SetTimeDilation(0.5f);
	Fixture.World->Tick(LEVELTICK_TimeOnly, 0.2f);
	TestTrue(TEXT("World time dilation also scales the interval"),
		FMath::IsNearlyEqual(Intervals->GetIntervalRemainingTime(Actor, Attack), 1.7f, 0.001f));
	APlayerState* Pauser = Fixture.World->SpawnActor<APlayerState>();
	Fixture.World->GetWorldSettings()->SetPauserPlayerState(Pauser);
	const float BeforePause = Intervals->GetIntervalRemainingTime(Actor, Attack);
	const double RealTime = Fixture.World->GetRealTimeSeconds();
	Fixture.World->Tick(LEVELTICK_TimeOnly, 0.2f);
	TestTrue(TEXT("The world was actually paused"), Fixture.World->IsPaused());
	TestTrue(TEXT("Real time passes during the paused tick"), Fixture.World->GetRealTimeSeconds() > RealTime);
	TestEqual(TEXT("A paused world does not consume the action interval"), Intervals->GetIntervalRemainingTime(Actor, Attack), BeforePause);
	Fixture.World->GetWorldSettings()->SetPauserPlayerState(nullptr);
	Fixture.World->GetWorldSettings()->SetTimeDilation(1.0f);
	for (int32 Index = 0; Index < 21; ++Index) { Fixture.World->Tick(LEVELTICK_TimeOnly, 0.1f); }
	TestTrue(TEXT("Expiration becomes ready without a timer callback"), Intervals->IsIntervalReady(Actor, Attack));
	TestEqual(TEXT("Expired channels report zero remaining time"), Intervals->GetIntervalRemainingTime(Actor, Attack), 0.0f);
	TestTrue(TEXT("An expired channel can be acquired again"), Intervals->TryStartInterval(Actor, Attack, 1, 1));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FActionIntervalValidation, "IronicRPG.RPGCore.ActionInterval.ValidationAndLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FActionIntervalValidation::RunTest(const FString& Parameters)
{
	using namespace ActionIntervalTests;
	FWorld Fixture;
	FWorld Other;
	auto* Intervals = Fixture.World->GetSubsystem<UActionIntervalSubsystem>();
	AActor* Actor = Fixture.World->SpawnActor<AActor>();
	AActor* Foreign = Other.World->SpawnActor<AActor>();
	TestFalse(TEXT("A missing actor is never ready"), Intervals->IsIntervalReady(nullptr, Attack));
	TestFalse(TEXT("An empty tag is not a shared default channel"), Intervals->TryStartInterval(Actor, FGameplayTag(), 1, 1));
	TestFalse(TEXT("Actors cannot write another world's intervals"), Intervals->TryStartInterval(Foreign, Attack, 1, 1));
	TestFalse(TEXT("Actors cannot preview another world's intervals"), Intervals->IsIntervalReady(Foreign, Attack));
	TestFalse(TEXT("Negative intervals fail"), Intervals->TryStartInterval(Actor, Attack, -1, 1));
	TestFalse(TEXT("Reversed bounds fail"), Intervals->TryStartInterval(Actor, Attack, 2, 1));
	TestFalse(TEXT("Nonfinite bounds fail"), Intervals->TryStartInterval(Actor, Attack, 1, std::numeric_limits<float>::infinity()));
	TestFalse(TEXT("NaN bounds fail"), Intervals->TryStartInterval(Actor, Attack, std::numeric_limits<float>::quiet_NaN(), 1));
	TestTrue(TEXT("Invalid requests did not consume the channel"), Intervals->IsIntervalReady(Actor, Attack));
	for (int32 Index = 0; Index < 20; ++Index)
	{
		TestTrue(TEXT("Random bounded intervals start"), Intervals->TryStartInterval(Actor, Attack, 0.25f, 0.75f));
		const float Remaining = Intervals->GetIntervalRemainingTime(Actor, Attack);
		TestTrue(TEXT("A random deadline stays within the configured bounds"), Remaining >= 0.25f && Remaining <= 0.75f);
		Intervals->ResetInterval(Actor, Attack);
	}
	Fixture.World->InitializeActorsForPlay(FURL());
	Actor->DispatchBeginPlay();
	Intervals->TryStartInterval(Actor, Attack, 10, 10);
	Actor->RouteEndPlay(EEndPlayReason::RemovedFromWorld);
	TestTrue(TEXT("EndPlay clears the actor's previous deadline"), Intervals->IsIntervalReady(Actor, Attack));
	TestEqual(TEXT("EndPlay removed storage rather than just hiding the deadline"), Intervals->ResetAllIntervals(Actor), 0);
	Intervals->TryStartInterval(Actor, Interact, 10, 10);
	Actor->Destroy();
	TestFalse(TEXT("A destroyed actor cannot acquire an interval"), Intervals->TryStartInterval(Actor, Attack, 1, 1));
	TestTrue(TEXT("The other world remains independent"), Other.World->GetSubsystem<UActionIntervalSubsystem>()->IsIntervalReady(Foreign, Attack));
	return true;
}
#endif
