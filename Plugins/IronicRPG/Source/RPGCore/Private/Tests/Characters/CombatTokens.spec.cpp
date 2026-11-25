// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Tests/Characters/CombatTokenTestTypes.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"

namespace CombatTokenTests
{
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
		UCombatTokenTestComponent* Make(int32 Capacity = 1)
		{
			AActor* Owner = World->SpawnActor<AActor>();
			auto* Combat = NewObject<UCombatTokenTestComponent>(Owner);
			Combat->SetCapacity(Capacity);
			Owner->AddInstanceComponent(Combat);
			Combat->RegisterComponent();
			return Combat;
		}
		~FWorld() { World->DestroyWorld(false); GEngine->DestroyWorldContext(World); }
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCombatTokenPoolTest, "IronicRPG.RPGCore.CombatTokens.SharedPool",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCombatTokenPoolTest::RunTest(const FString& Parameters)
{
	CombatTokenTests::FWorld World;
	auto* Target = World.Make(2);
	auto* A = World.Make();
	auto* B = World.Make();
	auto* C = World.Make();
	TestFalse(TEXT("The target need not enter combat to have a pool"), Target->IsInCombat());
	for (int32 Index = 0; Index < 20; ++Index) { TestTrue(TEXT("Repeated previews are allowed"), A->CanAcquireAttackTokens(Target->GetOwner(), 1)); }
	TestEqual(TEXT("Preview does not allocate capacity"), Target->GetAvailableCombatTokens(), 2);
	FAttackTokenHandle First;
	FAttackTokenHandle Second;
	FAttackTokenHandle Denied;
	TestTrue(TEXT("First weighted allocation succeeds"), A->TryAcquireAttackTokens(Target->GetOwner(), 1, First));
	TestTrue(TEXT("A second attacker shares the same pool"), B->TryAcquireAttackTokens(Target->GetOwner(), 1, Second));
	TestFalse(TEXT("A third attacker cannot overbook"), C->TryAcquireAttackTokens(Target->GetOwner(), 1, Denied));
	TestFalse(TEXT("A holder cannot reserve twice"), A->TryAcquireAttackTokens(Target->GetOwner(), 1, Denied));
	TestFalse(TEXT("Another actor cannot return a copied handle"), C->ReleaseAttackTokens(First));
	TestTrue(TEXT("Entering combat preserves existing reservations"), Target->RequestEnterCombat());
	Target->RequestExitCombat();
	Target->RequestEnterCombat();
	TestEqual(TEXT("Combat reentry does not manufacture new capacity"), Target->GetAvailableCombatTokens(), 0);
	FAttackTokenHandle Copy = First;
	TestTrue(TEXT("The holder returns its own reservation"), A->ReleaseAttackTokens(First));
	TestFalse(TEXT("A copied capability cannot return the same reservation twice"), A->ReleaseAttackTokens(Copy));
	TestEqual(TEXT("A repeated return cannot overfill the pool"), Target->GetAvailableCombatTokens(), 1);
	B->ReleaseAttackTokens(Second);
	TestTrue(TEXT("A cost equal to the whole pool succeeds"), C->TryAcquireAttackTokens(Target->GetOwner(), 2, Denied));
	TestEqual(TEXT("Weighted requests account for the entire cost"), Target->GetAvailableCombatTokens(), 0);
	C->ReleaseAttackTokens(Denied);
	FAttackTokenHandle Prepared;
	A->RequestEnterCombat();
	A->TryAcquireAttackTokens(Target->GetOwner(), 1, Prepared);
	A->RequestExitCombat();
	TestEqual(TEXT("An exiting requester returns its unstarted reservation"), Target->GetAvailableCombatTokens(), 2);
	A->RequestEnterCombat();
	TestTrue(TEXT("An automatically returned handle can be reused as an output"), A->TryAcquireAttackTokens(Target->GetOwner(), 1, Prepared));
	A->ReleaseAttackTokens(Prepared);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCombatTokenLifecycleTest, "IronicRPG.RPGCore.CombatTokens.DestructionAndTargets",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCombatTokenLifecycleTest::RunTest(const FString& Parameters)
{
	CombatTokenTests::FWorld World;
	auto* TargetA = World.Make();
	auto* TargetB = World.Make();
	auto* A = World.Make();
	auto* B = World.Make();
	FAttackTokenHandle HA;
	FAttackTokenHandle HB;
	TestFalse(TEXT("Zero cost is not an implicit bypass"), A->TryAcquireAttackTokens(TargetA->GetOwner(), 0, HA));
	TestFalse(TEXT("Negative cost is rejected"), A->TryAcquireAttackTokens(TargetA->GetOwner(), -1, HA));
	A->TryAcquireAttackTokens(TargetA->GetOwner(), 1, HA);
	TestTrue(TEXT("Different targets have independent pools"), B->TryAcquireAttackTokens(TargetB->GetOwner(), 1, HB));
	A->GetOwner()->Destroy();
	TestEqual(TEXT("Destroying the requester returns the target capacity"), TargetA->GetAvailableCombatTokens(), 1);
	TargetB->GetOwner()->Destroy();
	TestFalse(TEXT("Destroying a pool invalidates its old allocation"), B->ReleaseAttackTokens(HB));
	HB = {};
	TestTrue(TEXT("A holder can acquire a new target after the old pool is destroyed"), B->TryAcquireAttackTokens(TargetA->GetOwner(), 1, HB));
	return true;
}
#endif
