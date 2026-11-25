// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "AI/CombatTerritory.h"
#include "AI/CombatTerritoryComponent.h"
#include "Tests/StateTreeAITestTypes.h"
#include "StateTree/StateTreeReturnToTerritoryTask.h"
#include "Components/SphereComponent.h"
#include "Components/StateTreeAIComponentSchema.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Navigation/PathFollowingComponent.h"
#include "NavigationPath.h"
#include "AbstractNavData.h"
#include "Perception/AIPerceptionComponent.h"
#include "Perception/AISense_Sight.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "StateTree.h"
#include "StateTreeEditorData.h"
#include "StateTreeCompiler.h"
#include "StateTreeCompilerLog.h"
#include "StateTreeExecutionContext.h"

namespace CombatTerritoryTests
{
	struct FWorld
	{
		UWorld* World;
		AStateTreeAITestCharacter* Enemy;
		AStateTreeAITestCharacter* Target;
		AEngagementSelectionProbeController* Controller;
		ACombatTerritory* Volume;
		UCombatTerritoryComponent* Policy;
		FActorSpawnParameters Spawn;
		FWorld()
		{
			const auto Values = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(true)
				.CreateNavigation(false).CreateAISystem(true).ShouldSimulatePhysics(false).CreateFXSystem(false);
			World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
			GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
			Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			Volume = World->SpawnActor<ACombatTerritory>(Spawn);
			Volume->OuterSphere->SetSphereRadius(1000);
			Volume->InnerRadius = 600;
			Enemy = World->SpawnActor<AStateTreeAITestCharacter>(FVector::ZeroVector, FRotator::ZeroRotator, Spawn);
			Target = World->SpawnActor<AStateTreeAITestCharacter>(FVector(300, 0, 0), FRotator::ZeroRotator, Spawn);
			Enemy->SetTeamTag(FGameplayTag::RequestGameplayTag(TEXT("Team.Enemy")));
			Target->SetTeamTag(FGameplayTag::RequestGameplayTag(TEXT("Team.Ally")));
			Controller = World->SpawnActor<AEngagementSelectionProbeController>(Spawn);
			Controller->Possess(Enemy);
			Policy = NewObject<UCombatTerritoryComponent>(Enemy);
			Enemy->AddInstanceComponent(Policy);
			Policy->RegisterComponent();
			Policy->BindTerritory();
		}
		~FWorld()
		{
			World->DestroyWorld(false);
			GEngine->DestroyWorldContext(World);
		}
		void Update(float Delta) { Policy->TickComponent(Delta, LEVELTICK_All, nullptr); }
		void Sense()
		{
			auto* Perception = Controller->GetPerceptionComponent();
			Perception->RegisterStimulus(Target, FAIStimulus(*GetDefault<UAISense_Sight>(), 1, Target->GetActorLocation(), Enemy->GetActorLocation()));
			Perception->ProcessStimuli();
			Controller->RefreshEngagementTarget();
		}
		void ReturnFromOutside()
		{
			Enemy->SetActorLocation(FVector(1100, 0, 0));
			Update(0.1f);
		}
	};

	UStateTree* MakeReturnTree(FAutomationTestBase& Test)
	{
		auto* Tree = NewObject<UStateTree>();
		auto* Editor = NewObject<UStateTreeEditorData>(Tree);
		Tree->EditorData = Editor;
		Editor->Schema = NewObject<UStateTreeAIComponentSchema>(Editor);
		auto& Root = Editor->AddSubTree(TEXT("Return"));
		auto& Condition = Root.AddEnterCondition<FStateTreeReturningToTerritoryCondition>();
		auto& Task = Root.AddTask<FStateTreeReturnToTerritoryTask>();
		for (const auto& Desc : Editor->Schema->GetContextDataDescs())
		{
			if (Desc.Name == TEXT("AIController"))
			{
				Editor->AddPropertyBinding(FPropertyBindingPath(Desc.ID), FPropertyBindingPath(Task.ID, TEXT("AIController")));
			}
			if (Desc.Name == TEXT("Actor"))
			{
				Editor->AddPropertyBinding(FPropertyBindingPath(Desc.ID), FPropertyBindingPath(Condition.ID, TEXT("Actor")));
			}
		}
		Root.AddTransition(EStateTreeTransitionTrigger::OnStateSucceeded, EStateTreeTransitionType::Succeeded);
		Root.AddTransition(EStateTreeTransitionTrigger::OnStateFailed, EStateTreeTransitionType::Failed);
		FStateTreeCompilerLog Log;
		FStateTreeCompiler Compiler(Log);
		return Test.TestTrue(TEXT("Return task and condition compile in the AI schema"), Compiler.Compile(*Tree)) ? Tree : nullptr;
	}
}
using namespace CombatTerritoryTests;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerritoryBinding, "IronicRPG.RPGAI.Territory.BindingAndBuffer",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTerritoryBinding::RunTest(const FString& Parameters)
{
	FWorld F;
	TestTrue(TEXT("Containing sphere binds without an explicit reference"), UCombatTerritoryComponent::Find(F.Enemy) == F.Policy);
	const FVector Home = F.Policy->GetReturnLocation();
	F.Enemy->SetActorLocation(FVector(800, 0, 0));
	TestFalse(TEXT("Buffer rejects further outward movement"), F.Policy->AllowsGoal(FVector(900, 0, 0)));
	TestTrue(TEXT("Buffer permits inward movement"), F.Policy->AllowsGoal(FVector(500, 0, 0)));
	TestTrue(TEXT("Preferred goal moves into the inner sphere"), F.Volume->Contains(F.Policy->ConstrainGoal(FVector(950, 0, 0)), true));
	TestEqual(TEXT("Chasing does not move home"), F.Policy->GetReturnLocation(), Home);
	TestTrue(TEXT("Repeated binding is idempotent"), F.Policy->BindTerritory());
	TestEqual(TEXT("Repeated binding during chase does not recapture home"), F.Policy->GetReturnLocation(), Home);
	TestFalse(TEXT("Sphere rejects excessive vertical distance"), F.Policy->AllowsGoal(FVector(0, 0, 1001)));
	F.Volume->SetActorScale3D(FVector(2));
	TestEqual(TEXT("Uniform scale affects outer radius"), F.Volume->GetOuterRadius(), 2000.0f);
	TestEqual(TEXT("Uniform scale affects inner radius"), F.Volume->GetInnerRadius(), 1200.0f);
	TestTrue(TEXT("Characters without policy retain unrestricted movement"), UCombatTerritoryComponent::CanMoveTo(F.Target, FVector(10000)));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerritorySelection, "IronicRPG.RPGAI.Territory.SelectionHysteresis",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTerritorySelection::RunTest(const FString& Parameters)
{
	FWorld F;
	F.Target->SetActorLocation(FVector(800, 0, 0));
	F.Sense();
	TestNull(TEXT("Sight outside inner sphere does not acquire"), F.Controller->CurrentEngagementTarget.Get());
	F.Target->SetActorLocation(FVector(500, 0, 0));
	F.Update(0.1f);
	TestEqual(TEXT("Crossing inward acquires without a fresh stimulus"), F.Controller->CurrentEngagementTarget.Get(), static_cast<AActor*>(F.Target));
	F.Enemy->CombatComponent->RequestEnterCombat();
	F.Target->SetActorLocation(FVector(900, 0, 0));
	F.Update(0.1f);
	TestEqual(TEXT("Current target is retained in outer band"), F.Controller->CurrentEngagementTarget.Get(), static_cast<AActor*>(F.Target));
	F.Target->SetActorLocation(FVector(1001, 0, 0));
	F.Update(0.1f);
	TestNull(TEXT("Crossing outer limit clears engagement"), F.Controller->CurrentEngagementTarget.Get());
	F.Controller->bOverrideSelection = true;
	F.Controller->ForcedSelection = F.Target;
	F.Controller->RefreshEngagementTarget();
	TestNull(TEXT("Policy override cannot bypass native territory validation"), F.Controller->CurrentEngagementTarget.Get());
	F.Target->SetActorLocation(FVector(800, 0, 0));
	F.Update(0.1f);
	TestNull(TEXT("Returning only to outer band does not reacquire"), F.Controller->CurrentEngagementTarget.Get());
	F.Enemy->CombatComponent->RequestExitCombat();
	F.Update(F.Policy->ReturnDelay);
	TestTrue(TEXT("Early combat-exit transition cannot discard boundary-loss return"), F.Policy->IsReturning());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerritoryReturn, "IronicRPG.RPGAI.Territory.ReturnAndReentry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTerritoryReturn::RunTest(const FString& Parameters)
{
	FWorld F;
	F.Policy->ReturnDelay = 1;
	F.Enemy->SetActorLocation(FVector(800, 0, 0));
	F.Enemy->CombatComponent->RequestEnterCombat();
	F.Update(0.5f);
	TestFalse(TEXT("No-target grace does not return immediately"), F.Policy->IsReturning());
	F.Enemy->CombatComponent->RequestExitCombat();
	F.Controller->RefreshEngagementTarget();
	F.Update(0.5f);
	TestTrue(TEXT("Repeated perception refresh does not extend return deadline"), F.Policy->IsReturning());
	TestFalse(TEXT("Return exits individual combat"), F.Enemy->CombatComponent->IsInCombat());
	TestFalse(TEXT("Combat entry is rejected while returning"), F.Enemy->CombatComponent->RequestEnterCombat());
	F.Sense();
	TestNull(TEXT("Sight cannot interrupt return"), F.Controller->CurrentEngagementTarget.Get());
	TestFalse(TEXT("Unreached home cannot complete return"), F.Policy->CompleteReturn());
	F.Enemy->SetActorLocation(F.Policy->GetReturnLocation());
	TestTrue(TEXT("Reaching home inside inner sphere completes return"), F.Policy->CompleteReturn());
	TestFalse(TEXT("Return latch clears"), F.Policy->IsReturning());
	TestEqual(TEXT("Existing visible inner target can be acquired again"), F.Controller->CurrentEngagementTarget.Get(), static_cast<AActor*>(F.Target));
	TestTrue(TEXT("Normal combat policy may enter again"), F.Enemy->CombatComponent->RequestEnterCombat());
	F.ReturnFromOutside();
	TestTrue(TEXT("External displacement starts return without waiting for target grace"), F.Policy->IsReturning());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerritoryPaths, "IronicRPG.RPGAI.Territory.PathAndRequestGuards",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTerritoryPaths::RunTest(const FString& Parameters)
{
	FWorld F;
	FAIMoveRequest Request;
	Request.SetGoalLocation(FVector(500, 0, 0));
	FNavPathSharedPtr Path = MakeShared<FNavigationPath, ESPMode::ThreadSafe>();
	Path->GetPathPoints().Add(FNavPathPoint(FVector::ZeroVector));
	Path->GetPathPoints().Add(FNavPathPoint(FVector(1100, 0, 0)));
	Path->GetPathPoints().Add(FNavPathPoint(FVector(500, 0, 0)));
	TestFalse(TEXT("Legal endpoint does not excuse an outside detour"), F.Policy->AllowsPath(*Path));
	TestFalse(TEXT("Native RequestMove rejects the outside detour"), F.Controller->RequestMove(Request, Path).IsValid());
	Path->GetPathPoints()[1].Location = FVector(300, 100, 0);
	TestTrue(TEXT("Entirely internal path is allowed"), F.Policy->AllowsPath(*Path));
	FAbstractNavigationPath Direct;
	Direct.GetPathPoints().Add(FNavPathPoint(F.Enemy->GetNavAgentLocation()));
	Direct.GetPathPoints().Add(FNavPathPoint(FVector(0, 0, 995)));
	TestTrue(TEXT("Direct movement endpoint already uses actor center, not feet"), F.Policy->AllowsPath(Direct));
	Request = FAIMoveRequest(FVector(1100, 0, 0));
	const FPathFollowingRequestResult Result = F.Controller->MoveTo(Request);
	TestEqual(FString::Printf(TEXT("MoveTo refuses outside goal (goal=%s, allowed=%d, result=%d)"), *Request.GetGoalLocation().ToString(),
		F.Policy->AllowsGoal(Request.GetGoalLocation()), static_cast<int32>(Result.Code.GetValue())),
		Result.Code.GetValue(), EPathFollowingRequestResult::Failed);
	F.ReturnFromOutside();
	const FVector FeetOffset = F.Enemy->GetNavAgentLocation() - F.Enemy->GetActorLocation();
	Path->GetPathPoints()[0].Location = FVector(1100, 0, 0) + FeetOffset;
	Path->GetPathPoints()[1].Location = FVector(900, 0, 0) + FeetOffset;
	Path->GetPathPoints()[2].Location = FeetOffset;
	TestTrue(TEXT("Displaced actor can return monotonically into sphere"), F.Policy->AllowsPath(*Path));
	F.Enemy->SetActorLocation(FVector(950, 0, 0));
	TestTrue(TEXT("Retained return path ignores already-traversed outside point"), F.Policy->AllowsPath(*Path, 1));
	Path->GetPathPoints()[1].Location = FVector(1200, 0, 0) + FeetOffset;
	TestFalse(TEXT("Return path cannot travel farther outward"), F.Policy->AllowsPath(*Path, 1));
	Path->GetPathPoints()[1].Location = FVector(900, 0, 0) + FeetOffset;
	Path->GetPathPoints()[2].Location = FVector(500, 0, 0) + FeetOffset;
	TestFalse(TEXT("Returning cannot accept a different internal destination"), F.Policy->AllowsPath(*Path, 1));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerritoryStateTree, "IronicRPG.RPGAI.Territory.ReturnStateTree",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTerritoryStateTree::RunTest(const FString& Parameters)
{
	FWorld F;
	F.ReturnFromOutside();
	UStateTree* Tree = MakeReturnTree(*this);
	if (!Tree) { return false; }
	FStateTreeInstanceData Instance;
	FStateTreeExecutionContext Context(*F.Controller, *Tree, Instance);
	Context.SetContextDataByName(TEXT("AIController"), FStateTreeDataView(F.Controller));
	Context.SetContextDataByName(TEXT("Actor"), FStateTreeDataView(F.Enemy));
	TestEqual(TEXT("Return state starts despite unavailable navigation"), Context.Start(), EStateTreeRunStatus::Running);
	for (int32 I = 0; I < 4; ++I)
	{
		TestEqual(TEXT("Failed navigation retries without completing or reentering combat"), Context.Tick(0.6f), EStateTreeRunStatus::Running);
	}
	TestTrue(TEXT("Navigation failure retains return latch"), F.Policy->IsReturning());
	F.Enemy->SetActorLocation(F.Policy->GetReturnLocation());
	F.Enemy->GetCharacterMovement()->Velocity = FVector::ZeroVector;
	TestEqual(TEXT("Actual home arrival completes state"), Context.Tick(0.1f), EStateTreeRunStatus::Succeeded);
	TestFalse(TEXT("Successful return clears policy latch"), F.Policy->IsReturning());
	Context.Stop();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTerritoryLifecycle, "IronicRPG.RPGAI.Territory.ControlAndLifetime",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTerritoryLifecycle::RunTest(const FString& Parameters)
{
	FWorld F;
	F.ReturnFromOutside();
	APlayerController* Player = F.World->SpawnActor<APlayerController>(F.Spawn);
	Player->Possess(F.Enemy);
	TestNull(TEXT("Player control does not enforce enemy AI policy"), UCombatTerritoryComponent::Find(F.Enemy));
	TestTrue(TEXT("Player movement remains unrestricted"), UCombatTerritoryComponent::CanMoveTo(F.Enemy, FVector(5000, 0, 0)));
	F.Update(0.1f);
	TestFalse(TEXT("Old AI return latch is discarded on player handoff"), F.Policy->IsReturning());
	F.Controller->Possess(F.Enemy);
	F.Update(0.1f);
	TestTrue(TEXT("AI reentry outside sphere starts recovery"), F.Policy->IsReturning());
	F.Volume->Destroy();
	F.Update(0.1f);
	TestNull(TEXT("Destroyed territory cannot leave an active stale policy"), UCombatTerritoryComponent::Find(F.Enemy));
	TestFalse(TEXT("Destroyed territory releases return latch"), F.Policy->IsReturning());
	return true;
}
#endif
