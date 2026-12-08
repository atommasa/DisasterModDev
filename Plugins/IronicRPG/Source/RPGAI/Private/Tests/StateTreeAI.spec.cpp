// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Tests/StateTreeAITestTypes.h"
#include "StateTree/StateTreePartyFollowTask.h"
#include "PartyFollow/PartyFollowFormation.h"
#include "StateTree/StateTreeStrafeAroundPlayerTask.h"
#include "StateTree/StrafeGeometry.h"
#include "StateTree/PositioningPhase.h"
#include "StateTree/StrafeLocalSteering.h"
#include "Components/BoxComponent.h"
#include "Components/CapsuleComponent.h"
#include "StateTree/StrafeSlotSubsystem.h"
#include "StateTree/MeleeContactSubsystem.h"
#include "StateTree/StateTreeFindFollowLocationTask.h"
#include "StateTree/StateTreeGetEngagementTargetTask.h"
#include "StateTree/StateTreeEvaluateEngagementTargetTask.h"
#include "StateTree/StateTreeCombatStateCondition.h"
#include "StateTree/StateTreeStoryModeCondition.h"
#include "StateTree/StateTreeCombatStateTask.h"
#include "StateTree/StateTreeGetLastSeenLocationTask.h"
#include "StateTree/StateTreeLastSeenLocationCondition.h"
#include "Tasks/StateTreeMoveToTask.h"
#include "Navigation/PathFollowingComponent.h"
#include "NavMesh/NavMeshPath.h"
#include "Controllers/RPGAIController.h"
#include "CharacterSubsystem.h"
#include "Abilities/RPGAbilitySystemComponent.h"
#include "Characters/Components/CombatComponent.h"
#include "Characters/Attributes/RPGAttributeSet.h"
#include "Components/StateTreeAIComponent.h"
#include "Perception/AIPerceptionComponent.h"
#include "Perception/AISense_Damage.h"
#include "Perception/AISense_Hearing.h"
#include "Perception/AISense_Sight.h"
#include "Perception/AISenseConfig_Sight.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Perception/AIPerceptionSystem.h"
#include "Components/StateTreeAIComponentSchema.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "UObject/StrongObjectPtr.h"
#include "Engine/Engine.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "StateTree.h"
#include "StateTreeCompiler.h"
#include "StateTreeCompilerLog.h"
#include "StateTreeEditorData.h"
#include "StateTreeExecutionContext.h"
#include "UObject/UnrealType.h"
#include "TimerManager.h"

namespace
{
	struct FStateTreeAIWorld
	{
		UWorld* World = nullptr;
		FActorSpawnParameters SpawnParameters;
		explicit FStateTreeAIWorld(bool bCreateAISystem = false, bool bCreateNavigation = false)
		{
			SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			const UWorld::InitializationValues Values = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(true)
				.CreateNavigation(bCreateNavigation).CreateAISystem(bCreateAISystem).ShouldSimulatePhysics(false).CreateFXSystem(false);
			World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
			GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
		}
		~FStateTreeAIWorld()
		{
			World->DestroyWorld(false);
			GEngine->DestroyWorldContext(World);
		}
	};

	UStateTree* MakeFollowTree(FAutomationTestBase& Test, bool bStopOnTagEvent = false, bool bStopOnPerceptionEvent = false,
		bool bStopOnCombatEvent = false, float UpdateInterval = 0.1f, TOptional<bool> StoryEventWhen = {}, bool bPerceptionRequiresStoryExit = false)
	{
		UStateTree* Tree = NewObject<UStateTree>();
		UStateTreeEditorData* Editor = NewObject<UStateTreeEditorData>(Tree);
		Tree->EditorData = Editor;
		Editor->Schema = NewObject<UStateTreeAIComponentSchema>(Editor);
		UStateTreeState& Root = Editor->AddSubTree(TEXT("Root"));
		auto& Find = Root.AddTask<FStateTreeFindFollowLocationTask>();
		Find.SetNodeName(TEXT("Find Follow Location"));
		Find.Instance.GetMutable<FStateTreeFindFollowLocationInstanceData>().UpdateInterval = UpdateInterval;
		auto& Move = Root.AddTask<FStateTreePartyFollowTask>();
		Move.SetNodeName(TEXT("Move To Follow Location"));
		Root.AddTransition(EStateTreeTransitionTrigger::OnStateFailed, EStateTreeTransitionType::Failed);
		for (const FStateTreeExternalDataDesc& Desc : Editor->Schema->GetContextDataDescs())
		{
			if (Desc.Name == TEXT("AIController"))
			{
				Editor->AddPropertyBinding(FPropertyBindingPath(Desc.ID), FPropertyBindingPath(Find.ID, TEXT("AIController")));
				Editor->AddPropertyBinding(FPropertyBindingPath(Desc.ID), FPropertyBindingPath(Move.ID, TEXT("AIController")));
			}
		}
		Editor->AddPropertyBinding(FPropertyBindingPath(Find.ID, TEXT("Target")), FPropertyBindingPath(Move.ID, TEXT("Target")));
		if (bStopOnPerceptionEvent && !bPerceptionRequiresStoryExit)
		{
			Root.AddTransition(EStateTreeTransitionTrigger::OnEvent, FGameplayTag::RequestGameplayTag(TEXT("AI.StateTree.PerceptionChanged")),
				EStateTreeTransitionType::Succeeded);
		}
		if (bStopOnTagEvent)
		{
			Root.AddTransition(EStateTreeTransitionTrigger::OnEvent, FGameplayTag::RequestGameplayTag(TEXT("AI.StateTree.TagsChanged")),
				EStateTreeTransitionType::Succeeded);
		}
		if (bStopOnCombatEvent)
		{
			Root.AddTransition(EStateTreeTransitionTrigger::OnEvent, FGameplayTag::RequestGameplayTag(TEXT("AI.StateTree.CombatChanged")),
				EStateTreeTransitionType::Succeeded);
		}
		if (StoryEventWhen.IsSet())
		{
			auto& Transition = Root.AddTransition(EStateTreeTransitionTrigger::OnEvent,
				FGameplayTag::RequestGameplayTag(TEXT("AI.StateTree.StoryModeChanged")), EStateTreeTransitionType::Succeeded);
			auto& Condition = Transition.AddConditionWithOuter<FStateTreeStoryModeCondition>(&Root);
			Condition.Instance.GetMutable<FStateTreeStoryModeInstanceData>().bExpectedRequested = StoryEventWhen.GetValue();
			for (const auto& Desc : Editor->Schema->GetContextDataDescs())
			{
				if (Desc.Name == TEXT("AIController"))
				{ Editor->AddPropertyBinding(FPropertyBindingPath(Desc.ID), FPropertyBindingPath(Condition.ID, TEXT("Actor"))); }
			}
		}
		if (bPerceptionRequiresStoryExit)
		{
			auto& Story = Root.AddChildState(TEXT("Story"));
			auto& Autonomous = Root.AddChildState(TEXT("Autonomous"));
			auto& Perception = Autonomous.AddTransition(EStateTreeTransitionTrigger::OnEvent,
				FGameplayTag::RequestGameplayTag(TEXT("AI.StateTree.PerceptionChanged")), EStateTreeTransitionType::Succeeded)
				.AddConditionWithOuter<FStateTreeStoryModeCondition>(&Autonomous);
			Perception.Instance.GetMutable<FStateTreeStoryModeInstanceData>().bExpectedRequested = false;
			auto& Enter = Story.AddEnterCondition<FStateTreeStoryModeCondition>();
			auto& Exit = Story.AddTransition(EStateTreeTransitionTrigger::OnEvent,
				FGameplayTag::RequestGameplayTag(TEXT("AI.StateTree.StoryModeChanged")), EStateTreeTransitionType::GotoState, &Autonomous)
				.AddConditionWithOuter<FStateTreeStoryModeCondition>(&Story);
			Exit.Instance.GetMutable<FStateTreeStoryModeInstanceData>().bExpectedRequested = false;
			for (const auto& Desc : Editor->Schema->GetContextDataDescs())
			{
				if (Desc.Name != TEXT("AIController")) { continue; }
				Editor->AddPropertyBinding(FPropertyBindingPath(Desc.ID), FPropertyBindingPath(Enter.ID, TEXT("Actor")));
				Editor->AddPropertyBinding(FPropertyBindingPath(Desc.ID), FPropertyBindingPath(Exit.ID, TEXT("Actor")));
				Editor->AddPropertyBinding(FPropertyBindingPath(Desc.ID), FPropertyBindingPath(Perception.ID, TEXT("Actor")));
			}
		}
		FStateTreeCompilerLog Log;
		FStateTreeCompiler Compiler(Log);
		if (!Test.TestTrue(TEXT("The production follow task compiles in the AI schema"), Compiler.Compile(*Tree)))
		{
			return nullptr;
		}
		return Tree;
	}

	UStateTree* MakeFollowArrivalTree(FAutomationTestBase& Test, bool bUseActualSource = false)
	{
		UStateTree* Tree = NewObject<UStateTree>();
		auto* Editor = NewObject<UStateTreeEditorData>(Tree);
		Tree->EditorData = Editor;
		Editor->Schema = NewObject<UStateTreeAIComponentSchema>(Editor);
		UStateTreeState& Root = Editor->AddSubTree(TEXT("Root"));
		FGuid SourceId;
		if (bUseActualSource) { SourceId = Root.AddTask<FStateTreeFindFollowLocationTask>().ID; }
		else { SourceId = Root.AddTask<FStateTreeAITestTargetSourceTask>().ID; }
		auto& Move = Root.AddTask<FStateTreePartyFollowTask>();
		const FGuid MoveId = Move.ID;
		for (const auto& Desc : Editor->Schema->GetContextDataDescs())
		{
			if (Desc.Name == TEXT("AIController"))
			{
				Editor->AddPropertyBinding(FPropertyBindingPath(Desc.ID), FPropertyBindingPath(SourceId, TEXT("AIController")));
				Editor->AddPropertyBinding(FPropertyBindingPath(Desc.ID), FPropertyBindingPath(MoveId, TEXT("AIController")));
			}
		}
		Editor->AddPropertyBinding(FPropertyBindingPath(SourceId, TEXT("Target")), FPropertyBindingPath(MoveId, TEXT("Target")));
		auto& Waiting = Root.AddChildState(TEXT("AwaitingArrival"));
		auto& First = Root.AddChildState(TEXT("ArrivedOnce"));
		auto& Second = Root.AddChildState(TEXT("ArrivedTwice"));
		Waiting.AddTask<FStateTreeAITestTargetSourceTask>();
		First.AddTask<FStateTreeAITestTargetSourceTask>();
		Second.AddTask<FStateTreeAITestTargetSourceTask>();
		auto& FirstTransition = Waiting.AddTransition(EStateTreeTransitionTrigger::OnDelegate, EStateTreeTransitionType::GotoState, &First);
		Editor->AddPropertyBinding(FPropertyBindingPath(MoveId, TEXT("OnArrived")),
			FPropertyBindingPath(FirstTransition.ID, TEXT("DelegateListener")));
		auto& SecondTransition = First.AddTransition(EStateTreeTransitionTrigger::OnDelegate, EStateTreeTransitionType::GotoState, &Second);
		Editor->AddPropertyBinding(FPropertyBindingPath(MoveId, TEXT("OnArrived")),
			FPropertyBindingPath(SecondTransition.ID, TEXT("DelegateListener")));
		FStateTreeCompilerLog Log;
		FStateTreeCompiler Compiler(Log);
		return Test.TestTrue(TEXT("On Arrived binds to actual On Delegate transitions"), Compiler.Compile(*Tree)) ? Tree : nullptr;
	}

	UPartyCollaborationComponent* AddFollow(APawn* Pawn)
	{
		UPartyCollaborationComponent* Follow = NewObject<UPartyCollaborationComponent>(Pawn);
		Pawn->AddInstanceComponent(Follow);
		Follow->RegisterComponent();
		return Follow;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStateTreeAIControllerLifecycle, "IronicRPG.RPGAI.StateTree.ControllerLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStateTreeAIControllerLifecycle::RunTest(const FString& Parameters)
{
	FStateTreeAIWorld Fixture;
	UStateTree* Tree = MakeFollowTree(*this, true);
	if (!Tree) { return false; }
	ARPGAIController* Controller = Fixture.World->SpawnActor<ARPGAIController>(Fixture.SpawnParameters);
	AStateTreeAITestCharacter* Pawn = Fixture.World->SpawnActor<AStateTreeAITestCharacter>(Fixture.SpawnParameters);
	AddFollow(Pawn);
	UCharacterAsset* Asset = NewObject<UCharacterAsset>();
	FindFProperty<FSoftObjectProperty>(UCharacterAsset::StaticClass(), TEXT("StateTree"))->SetObjectPropertyValue_InContainer(Asset, Tree);
	Pawn->SetTestAsset(Asset);
	Pawn->SetCharacterData(FCharacterSaveData());
	Controller->DispatchBeginPlay();
	Controller->Possess(Pawn);
	TestNull(TEXT("The ST controller creates no Blackboard"), Controller->GetBlackboardComponent());
	TestEqual(TEXT("The only brain is StateTree"), Controller->GetBrainComponent(), static_cast<UBrainComponent*>(Controller->StateTreeComponent));
	TestFalse(TEXT("Initialization must finish before startup"), Controller->StateTreeComponent->IsRunning());
	Pawn->CompleteInitialization();
	TestTrue(TEXT("Initialization completion starts the tree"), Controller->StateTreeComponent->IsRunning());
	TestTrue(TEXT("Repeated startup is idempotent"), Controller->StartCharacterStateTree());
	Pawn->SetCharacterData(FCharacterSaveData());
	TestFalse(TEXT("Reloading character data suspends the brain"), Controller->StateTreeComponent->IsRunning());
	TFunction<void()> StaleCompletion = Pawn->TakePendingInitialization();
	Pawn->SetCharacterData(FCharacterSaveData());
	if (StaleCompletion) { StaleCompletion(); }
	TestFalse(TEXT("A superseded preload cannot mark the character ready"), Pawn->IsCharacterDataInitialized());
	TestFalse(TEXT("A superseded preload cannot restart the brain"), Controller->StateTreeComponent->IsRunning());
	Pawn->CompleteInitialization();
	TestTrue(TEXT("Reload completion restarts the brain"), Controller->StateTreeComponent->IsRunning());
	Pawn->SetCharacterData(FCharacterSaveData());
	Controller->UnPossess();
	Pawn->CompleteInitialization();
	TestFalse(TEXT("Completion after unpossess cannot restart the tree"), Controller->StateTreeComponent->IsRunning());
	Controller->Possess(Pawn);
	TestTrue(TEXT("Repossessing an initialized character starts a fresh execution"), Controller->StateTreeComponent->IsRunning());
	Pawn->AbilitySystemComponent->AddLooseGameplayTag(FGameplayTag::RequestGameplayTag(TEXT("AI.StateTree.PerceptionChanged")));
	Controller->StateTreeComponent->TickComponent(0.1f, LEVELTICK_All, nullptr);
	TestEqual(TEXT("ASC tag changes reach the authored event transition"),
		Controller->StateTreeComponent->GetStateTreeRunStatus(), EStateTreeRunStatus::Succeeded);
	TestTrue(TEXT("An ended execution can restart without changing possession"), Controller->StartCharacterStateTree());
	TestEqual(TEXT("Restart starts an active execution"), Controller->StateTreeComponent->GetStateTreeRunStatus(), EStateTreeRunStatus::Running);
	Controller->UnPossess();
	Controller->Possess(Pawn);
	TestTrue(TEXT("An ended tree can restart after handoff"), Controller->StateTreeComponent->IsRunning());
	Controller->Destroy();
	TestFalse(TEXT("Controller destruction stops execution"), Controller->StateTreeComponent->IsRunning());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStateTreeAIFollowLifetime, "IronicRPG.RPGAI.StateTree.FollowHoldAndInvalidLeader",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStateTreeAIFollowLifetime::RunTest(const FString& Parameters)
{
	FStateTreeAIWorld Fixture;
	UStateTree* Tree = MakeFollowTree(*this);
	if (!Tree) { return false; }
	AAIController* Controller = Fixture.World->SpawnActor<AAIController>(Fixture.SpawnParameters);
	APawn* Pawn = Fixture.World->SpawnActor<ACharacter>(Fixture.SpawnParameters);
	APawn* Leader = Fixture.World->SpawnActor<ACharacter>(Fixture.SpawnParameters);
	UPartyCollaborationComponent* Follow = AddFollow(Pawn);
	UPartyCollaborationComponent* LeaderFollow = AddFollow(Leader);
	Controller->Possess(Pawn);
	FStateTreeInstanceData Instance;
	FStateTreeExecutionContext Context(*Controller, *Tree, Instance);
	Context.SetContextDataByName(TEXT("AIController"), FStateTreeDataView(Controller));
	Context.SetContextDataByName(TEXT("Actor"), FStateTreeDataView(Pawn));
	TestEqual(TEXT("An unassigned party member waits for formation"), Context.Start(), EStateTreeRunStatus::Running);
	Leader->SetActorLocation(FVector(200.0f, 0.0f, 0.0f));
	LeaderFollow->SetAsLeader();
	Follow->SetAsFollower(Leader, 0, true);
	TestEqual(TEXT("A nearby follower holds before leader movement"), Context.Tick(0.2f), EStateTreeRunStatus::Running);
	TestEqual(TEXT("Hold does not request navigation"), Controller->GetMoveStatus(), EPathFollowingStatus::Idle);
	LeaderFollow->DisablePartyFollow();
	TestEqual(TEXT("Loss of the valid leader fails the action"), Context.Tick(0.2f), EStateTreeRunStatus::Failed);
	TestEqual(TEXT("A failed action leaves no movement"), Controller->GetMoveStatus(), EPathFollowingStatus::Idle);
	Context.Stop();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStateTreeAIRejectsMissingData, "IronicRPG.RPGAI.StateTree.RejectsMissingData",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStateTreeAIRejectsMissingData::RunTest(const FString& Parameters)
{
	FStateTreeAIWorld Fixture;
	ARPGAIController* Controller = Fixture.World->SpawnActor<ARPGAIController>(Fixture.SpawnParameters);
	Controller->DispatchBeginPlay();
	TestFalse(TEXT("No pawn cannot start"), Controller->StartCharacterStateTree());
	AStateTreeAITestCharacter* Pawn = Fixture.World->SpawnActor<AStateTreeAITestCharacter>(Fixture.SpawnParameters);
	Pawn->SetCharacterData(FCharacterSaveData());
	Pawn->CompleteInitialization();
	Controller->Possess(Pawn);
	TestFalse(TEXT("Missing tree cannot start or fall back to another brain"), Controller->StartCharacterStateTree());
	UCharacterAsset* Asset = NewObject<UCharacterAsset>();
	FindFProperty<FSoftObjectProperty>(UCharacterAsset::StaticClass(), TEXT("StateTree"))
		->SetObjectPropertyValue_InContainer(Asset, NewObject<UStateTree>());
	Pawn->SetTestAsset(Asset);
	TestFalse(TEXT("An uncompiled tree is rejected"), Controller->StartCharacterStateTree());
	Controller->UnPossess();
	TestFalse(TEXT("Initialization completion after detach cannot restart"), Controller->StartCharacterStateTree());
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStateTreeAIFollowPlayerPassage, "IronicRPG.RPGAI.StateTree.FollowPlayerPassage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStateTreeAIFollowPlayerPassage::RunTest(const FString& Parameters)
{
	UStateTree* Tree = MakeFollowTree(*this);
	if (!Tree) { return false; }
	TStrongObjectPtr<UGameInstance> GameInstance(NewObject<UGameInstance>(GEngine));
	GameInstance->InitializeStandalone(FName(*FGuid::NewGuid().ToString()));
	UWorld* World = GameInstance->GetWorld();
	ON_SCOPE_EXIT
	{
		GameInstance->Shutdown();
		World->DestroyWorld(false);
		GEngine->DestroyWorldContext(World);
	};
	World->CreateAISystem();
	World->InitializeActorsForPlay(FURL());
	UCharacterSubsystem* Party = GameInstance->GetSubsystem<UCharacterSubsystem>();
	if (!TestNotNull(TEXT("A real character subsystem supplies party membership"), Party)) { return false; }
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	APlayerController* PC = World->SpawnActor<APlayerController>(Spawn);
	AAIController* AI = World->SpawnActor<AAIController>(Spawn);
	AStateTreeAITestCharacter* Player = World->SpawnActor<AStateTreeAITestCharacter>(Spawn);
	AStateTreeAITestCharacter* Follower = World->SpawnActor<AStateTreeAITestCharacter>(Spawn);
	Player->SetCombatPartyTestIdentity(FRPGId(FName(TEXT("PassagePlayer"))));
	Follower->SetCombatPartyTestIdentity(FRPGId(FName(TEXT("PassageFollower"))));
	TestTrue(TEXT("The player and follower register"), Party->RegisterCharacter(Player) && Party->RegisterCharacter(Follower));
	FArrayProperty* PartyGuids = FindFProperty<FArrayProperty>(UCharacterSubsystem::StaticClass(), TEXT("PartyMemberGuids"));
	TArray<FGuid>& Members = *PartyGuids->ContainerPtrToValuePtr<TArray<FGuid>>(Party);
	Members = { Player->GetInstanceId(), Follower->GetInstanceId() };
	PC->Possess(Player);
	AI->Possess(Follower);
	Player->GetCapsuleComponent()->SetCollisionProfileName(TEXT("Pawn"));
	Follower->GetCapsuleComponent()->SetCollisionProfileName(TEXT("Pawn"));
	Player->SetActorLocation(FVector(-200.0, 0.0, 0.0));
	AddFollow(Player)->SetAsLeader();
	AddFollow(Follower)->SetAsFollower(Player, 0, true);

	const auto Sweep = [](ACharacter& Character, double Travel)
	{
		FHitResult Hit;
		Character.GetCharacterMovement()->SafeMoveUpdatedComponent(FVector(Travel, 0.0, 0.0), Character.GetActorQuat(), true, Hit);
		return Hit;
	};
	TestFalse(TEXT("Party capsules allow passage before the follow task starts"), Sweep(*Player, 400.0).bBlockingHit);
	Player->SetActorLocation(FVector(-200.0, 0.0, 0.0));
	FStateTreeInstanceData Instance;
	FStateTreeExecutionContext Context(*AI, *Tree, Instance);
	Context.SetContextDataByName(TEXT("AIController"), FStateTreeDataView(AI));
	Context.SetContextDataByName(TEXT("Actor"), FStateTreeDataView(Follower));
	TestEqual(TEXT("The real follow state starts"), Context.Start(), EStateTreeRunStatus::Running);
	TestFalse(TEXT("A player movement sweep passes the active follower"), Sweep(*Player, 400.0).bBlockingHit);
	TestTrue(TEXT("The player's sweep travels its full intended distance"), FMath::IsNearlyEqual(Player->GetActorLocation().X, 200.0, 0.1));
	TestFalse(TEXT("The AI capsule can also move through the paired player capsule"), Sweep(*Follower, 400.0).bBlockingHit);
	Follower->SetActorLocation(FVector::ZeroVector);
	Player->SetActorLocation(FVector(200.0, 0.0, 0.0));
	Members.Remove(Follower->GetInstanceId());
	Context.Tick(0.2f);
	TestTrue(TEXT("An AI with the same follow target but outside the live party blocks the player"), Sweep(*Player, -400.0).GetActor() == Follower);
	Player->SetActorLocation(FVector(200.0, 0.0, 0.0));
	Members.Add(Follower->GetInstanceId());
	Context.Tick(0.2f);
	UCapsuleComponent* PlayerCapsule = Player->GetCapsuleComponent();
	UCapsuleComponent* FollowerCapsule = Follower->GetCapsuleComponent();
	TestTrue(TEXT("The active follow state pairs the member again"), PlayerCapsule->GetMoveIgnoreComponents().Contains(FollowerCapsule));
	Context.Stop();
	TestFalse(TEXT("The player can still pass the party member after task exit"), Sweep(*Player, -400.0).bBlockingHit);

	Player->SetActorLocation(FVector(200.0, 0.0, 0.0));
	auto* Follow = Follower->FindComponentByClass<UPartyCollaborationComponent>();
	Follow->DisablePartyFollow();
	FollowerCapsule->IgnoreComponentWhenMoving(PlayerCapsule, true);
	Follow->SetAsFollower(Player, 0, true);
	Context.Start();
	Context.Stop();
	Follow->DisablePartyFollow();
	TestTrue(TEXT("Pair release preserves a preexisting ignore"), FollowerCapsule->GetMoveIgnoreComponents().Contains(PlayerCapsule));
	TestFalse(TEXT("Pair release removes its own ignore"), PlayerCapsule->GetMoveIgnoreComponents().Contains(FollowerCapsule));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStateTreeAIFollowMoveContinuity, "IronicRPG.RPGAI.StateTree.FollowMoveContinuity",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStateTreeAIFollowMoveContinuity::RunTest(const FString& Parameters)
{
	FStateTreeAIWorld Fixture;
	UStateTree* Tree = NewObject<UStateTree>();
	UStateTreeEditorData* Editor = NewObject<UStateTreeEditorData>(Tree);
	Tree->EditorData = Editor;
	Editor->Schema = NewObject<UStateTreeAIComponentSchema>(Editor);
	UStateTreeState& Root = Editor->AddSubTree(TEXT("Root"));
	auto& Source = Root.AddTask<FStateTreeAITestTargetSourceTask>();
	auto& Move = Root.AddTask<FStateTreePartyFollowTask>();
	Root.AddTransition(EStateTreeTransitionTrigger::OnStateFailed, EStateTreeTransitionType::Failed);
	for (const FStateTreeExternalDataDesc& Desc : Editor->Schema->GetContextDataDescs())
	{
		if (Desc.Name == TEXT("AIController"))
		{
			Editor->AddPropertyBinding(FPropertyBindingPath(Desc.ID), FPropertyBindingPath(Source.ID, TEXT("AIController")));
			Editor->AddPropertyBinding(FPropertyBindingPath(Desc.ID), FPropertyBindingPath(Move.ID, TEXT("AIController")));
		}
	}
	Editor->AddPropertyBinding(FPropertyBindingPath(Source.ID, TEXT("Target")), FPropertyBindingPath(Move.ID, TEXT("Target")));
	FStateTreeCompilerLog Log;
	FStateTreeCompiler Compiler(Log);
	if (!TestTrue(TEXT("A target producer binds into the move task"), Compiler.Compile(*Tree))) { return false; }

	AStateTreeAIMoveProbeController* Controller = Fixture.World->SpawnActor<AStateTreeAIMoveProbeController>(Fixture.SpawnParameters);
	APawn* Pawn = Fixture.World->SpawnActor<ACharacter>(Fixture.SpawnParameters);
	Controller->Possess(Pawn);
	Controller->DesiredTarget.Mode = EPartyFollowTargetMode::Move;
	Controller->DesiredTarget.Location = FVector(1000.0f, 0.0f, 0.0f);
	Controller->DesiredTarget.bIsValid = true;
	FStateTreeInstanceData Instance;
	FStateTreeExecutionContext Context(*Controller, *Tree, Instance);
	Context.SetContextDataByName(TEXT("AIController"), FStateTreeDataView(Controller));
	Context.SetContextDataByName(TEXT("Actor"), FStateTreeDataView(Pawn));
	TestEqual(TEXT("The source and mover start together"), Context.Start(), EStateTreeRunStatus::Running);
	TestEqual(TEXT("Initial target starts exactly one move"), Controller->MoveRequestCount, 1);
	Controller->DesiredTarget.Location += FVector(20.0f, 0.0f, 0.0f);
	Context.Tick(0.1f);
	TestEqual(TEXT("Target jitter keeps the active move"), Controller->MoveRequestCount, 1);
	Controller->DesiredTarget.Location += FVector(500.0f, 0.0f, 0.0f);
	Context.Tick(0.1f);
	TestEqual(TEXT("A fresh move has a minimum uninterrupted interval"), Controller->MoveRequestCount, 1);
	Context.Tick(0.5f);
	TestEqual(TEXT("A materially changed target eventually replans"), Controller->MoveRequestCount, 2);
	Controller->DesiredTarget.Mode = EPartyFollowTargetMode::Hold;
	Context.Tick(0.1f);
	TestEqual(TEXT("Hold does not issue a new move"), Controller->MoveRequestCount, 2);
	Controller->DesiredTarget.Mode = EPartyFollowTargetMode::Move;
	Context.Tick(0.1f);
	TestEqual(TEXT("Leaving Hold starts one fresh move"), Controller->MoveRequestCount, 3);
	Context.Stop();

	// Exercise the real PathFollowing lifecycle with a controlled straight path, not a NavMesh/PIE simulation.
	Controller->bUsePathFollowing = true;
	Controller->DesiredTarget.Location = FVector(1000.0f, 0.0f, Pawn->GetNavAgentLocation().Z);
	TestEqual(TEXT("The movement action can restart"), Context.Start(), EStateTreeRunStatus::Running);
	TestEqual(TEXT("A real path starts"), Controller->GetMoveStatus(), EPathFollowingStatus::Moving);
	TestEqual(TEXT("Restart submits one request"), Controller->MoveRequestCount, 4);
	Pawn->SetActorLocation(FVector(950.0f, 0.0f, 0.0f));
	Controller->DesiredTarget.Location.X += 40.0f;
	Context.Tick(0.1f);
	TestEqual(TEXT("A receding nearby goal replans before the old distance/time gates"), Controller->MoveRequestCount, 5);
	Controller->DesiredTarget.Location.X += 40.0f;
	Context.Tick(0.01f);
	TestEqual(TEXT("Early updates still have a minimum interval"), Controller->MoveRequestCount, 5);
	Controller->DesiredTarget.Mode = EPartyFollowTargetMode::RetryNavigation;
	Context.Tick(0.2f);
	TestEqual(TEXT("A short target outage preserves a valid path"), Controller->GetMoveStatus(), EPathFollowingStatus::Moving);
	Context.Tick(0.5f);
	TestEqual(TEXT("An old path is stopped after the grace period"), Controller->GetMoveStatus(), EPathFollowingStatus::Idle);
	TestEqual(TEXT("Unavailable targets never create movement tasks"), Controller->MoveRequestCount, 5);
	Controller->DesiredTarget.Mode = EPartyFollowTargetMode::Move;
	Context.Tick(0.1f);
	TestEqual(TEXT("A fresh target resumes automatically"), Controller->MoveRequestCount, 6);
	Controller->DesiredTarget.Mode = EPartyFollowTargetMode::RetryNavigation;
	++Controller->DesiredTarget.ConfigurationRevision;
	Context.Tick(0.1f);
	TestEqual(TEXT("A formation change cannot retain the previous formation path"), Controller->GetMoveStatus(), EPathFollowingStatus::Idle);
	Controller->DesiredTarget.Mode = EPartyFollowTargetMode::Move;
	Controller->bRejectMove = true;
	TestEqual(TEXT("A rejected move remains retryable"), Context.Tick(0.1f), EStateTreeRunStatus::Running);
	TestEqual(TEXT("The first rejected request is counted"), Controller->MoveRequestCount, 7);
	Context.Tick(0.01f);
	TestEqual(TEXT("Rejected moves are not recreated every tick"), Controller->MoveRequestCount, 7);
	Controller->bRejectMove = false;
	TestEqual(TEXT("Movement request recovery keeps the action alive"), Context.Tick(0.6f), EStateTreeRunStatus::Running);
	TestEqual(TEXT("Movement retries after the backoff"), Controller->MoveRequestCount, 8);
	const FNavPathSharedPtr LinkPath = Controller->GetPathFollowingComponent()->GetPath();
	if (TestTrue(TEXT("Recovery owns a real path"), LinkPath.IsValid()))
	{
		LinkPath->GetPathPoints()[0].Flags |= RECAST_STRAIGHTPATH_OFFMESH_CONNECTION;
		Controller->DesiredTarget.Location.X += 500.0f;
		Context.Tick(1.0f);
		TestEqual(TEXT("NavLink traversal defers even a normal replan"), Controller->MoveRequestCount, 8);
		Controller->DesiredTarget.Mode = EPartyFollowTargetMode::RetryNavigation;
		Context.Tick(0.8f);
		TestEqual(TEXT("Target loss does not cancel a NavLink mid-segment"), Controller->GetMoveStatus(), EPathFollowingStatus::Moving);
		LinkPath->GetPathPoints()[0].Flags &= ~RECAST_STRAIGHTPATH_OFFMESH_CONNECTION;
		Context.Tick(0.1f);
		TestEqual(TEXT("The expired path stops once the link segment ends"), Controller->GetMoveStatus(), EPathFollowingStatus::Idle);
	}
	Context.Stop();
	Controller->DesiredTarget.Mode = EPartyFollowTargetMode::Move;
	Controller->DesiredTarget.Location = Pawn->GetNavAgentLocation();
	Context.Start();
	Context.Tick(0.1f);
	TestEqual(TEXT("Standing at a ground goal does not recreate completed moves"), Controller->MoveRequestCount, 8);
	Context.Stop();

	Controller->DesiredTarget.Location = Pawn->GetNavAgentLocation() + FVector(85.0, 0.0, 0.0);
	Context.Start();
	TestEqual(TEXT("A normal request is active before the sidestep"), Controller->MoveRequestCount, 9);
	Controller->DesiredTarget.Mode = EPartyFollowTargetMode::Avoid;
	Controller->DesiredTarget.Location = Pawn->GetNavAgentLocation() + FVector(0.0, 22.0, 0.0);
	Context.Tick(0.01f);
	TestEqual(TEXT("A short sidestep replaces an active follow request immediately"), Controller->MoveRequestCount, 10);
	Context.Stop();
	Context.Start();
	TestEqual(TEXT("An isolated short sidestep is outside its own acceptance radius"), Controller->MoveRequestCount, 11);
	Context.Stop();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStateTreeAIFollowArrivalDelegate, "IronicRPG.RPGAI.StateTree.FollowArrivalDelegate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStateTreeAIFollowArrivalDelegate::RunTest(const FString& Parameters)
{
	FStateTreeAIWorld Fixture;
	UStateTree* Tree = MakeFollowArrivalTree(*this);
	if (!Tree) { return false; }
	auto* Controller = Fixture.World->SpawnActor<AStateTreeAIMoveProbeController>(Fixture.SpawnParameters);
	auto* Pawn = Fixture.World->SpawnActor<ACharacter>(Fixture.SpawnParameters);
	auto* Leader = Fixture.World->SpawnActor<ACharacter>(Fixture.SpawnParameters);
	Controller->Possess(Pawn);
	// This controlled world has no floor; set the grounded baseline explicitly.
	Pawn->GetCharacterMovement()->MovementMode = MOVE_Walking;
	const FVector Start = Pawn->GetActorLocation();
	Controller->DesiredTarget.bIsValid = true;
	Controller->DesiredTarget.Mode = EPartyFollowTargetMode::Move;
	Controller->DesiredTarget.LeaderActor = Leader;
	Controller->DesiredTarget.ConfigurationRevision = 1;
	Controller->DesiredTarget.Location = Pawn->GetNavAgentLocation() + FVector(400.0f, 0.0f, 0.0f);
	FStateTreeInstanceData Instance;
	FStateTreeExecutionContext Context(*Controller, *Tree, Instance);
	Context.SetContextDataByName(TEXT("AIController"), FStateTreeDataView(Controller));
	Context.SetContextDataByName(TEXT("Actor"), FStateTreeDataView(Pawn));
	Context.Start();
	TestTrue(TEXT("Being stationary far from the destination does not signal arrival"), Context.GetActiveStateNames().Contains(TEXT("AwaitingArrival")));
	Pawn->SetActorLocation(Start + FVector(400.0f, 0.0f, 0.0f));
	Pawn->GetCharacterMovement()->Velocity = FVector(100.0f, 0.0f, 0.0f);
	Context.Tick(0.1f);
	TestTrue(TEXT("Reaching the location while still moving does not signal arrival"), Context.GetActiveStateNames().Contains(TEXT("AwaitingArrival")));
	Pawn->GetCharacterMovement()->Velocity = FVector(0.0f, 0.0f, -100.0f);
	Context.Tick(0.1f);
	TestTrue(TEXT("Vertical movement also prevents arrival"), Context.GetActiveStateNames().Contains(TEXT("AwaitingArrival")));
	Pawn->GetCharacterMovement()->Velocity = FVector::ZeroVector;
	const EMovementMode PreviousMode = Pawn->GetCharacterMovement()->MovementMode;
	Pawn->GetCharacterMovement()->MovementMode = MOVE_Falling;
	Context.Tick(0.1f);
	TestTrue(TEXT("An airborne zero-velocity instant is not a resting arrival"), Context.GetActiveStateNames().Contains(TEXT("AwaitingArrival")));
	Pawn->GetCharacterMovement()->MovementMode = PreviousMode;
	Context.Tick(0.1f);
	TestTrue(TEXT("A stationary arrival triggers the bound transition"), Context.GetActiveStateNames().Contains(TEXT("ArrivedOnce")));
	for (int32 Index = 0; Index < 5; ++Index) { Context.Tick(0.1f); }
	TestTrue(TEXT("Staying at the location broadcasts only once"), Context.GetActiveStateNames().Contains(TEXT("ArrivedOnce")));
	Pawn->SetActorLocation(Start);
	Context.Tick(0.1f);
	Pawn->SetActorLocation(Start + FVector(400.0f, 0.0f, 0.0f));
	Context.Tick(0.1f);
	TestTrue(TEXT("Leaving and returning produces another arrival"), Context.GetActiveStateNames().Contains(TEXT("ArrivedTwice")));
	Context.Stop();

	for (const auto Mode : { EPartyFollowTargetMode::Hold, EPartyFollowTargetMode::Avoid, EPartyFollowTargetMode::RetryNavigation })
	{
		Controller->DesiredTarget.Mode = Mode;
		Context.Start();
		Context.Tick(0.1f);
		TestTrue(TEXT("Waiting, avoidance and navigation retry are not arrival"), Context.GetActiveStateNames().Contains(TEXT("AwaitingArrival")));
		Controller->DesiredTarget.Mode = EPartyFollowTargetMode::Move;
		Context.Tick(0.1f);
		TestTrue(TEXT("A new activation can notify an already stationary arrival"), Context.GetActiveStateNames().Contains(TEXT("ArrivedOnce")));
		++Controller->DesiredTarget.ConfigurationRevision;
		Context.Tick(0.1f);
		TestTrue(TEXT("A new formation can notify arrival at the same location"), Context.GetActiveStateNames().Contains(TEXT("ArrivedTwice")));
		Context.Stop();
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStateTreeAIFollowRestArrivalDelegate, "IronicRPG.RPGAI.StateTree.FollowRestArrivalDelegate",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStateTreeAIFollowRestArrivalDelegate::RunTest(const FString& Parameters)
{
	FStateTreeAIWorld Fixture;
	UStateTree* Tree = MakeFollowArrivalTree(*this, true);
	if (!Tree) { return false; }
	auto* Controller = Fixture.World->SpawnActor<AStateTreeAIMoveProbeController>(Fixture.SpawnParameters);
	auto* Pawn = Fixture.World->SpawnActor<ACharacter>(Fixture.SpawnParameters);
	auto* Leader = Fixture.World->SpawnActor<ACharacter>(Fixture.SpawnParameters);
	auto* LeaderFollow = AddFollow(Leader);
	auto* Follow = NewObject<UPartyFollowNavigationProbeComponent>(Pawn);
	Pawn->AddInstanceComponent(Follow);
	Follow->RegisterComponent();
	FindFProperty<FBoolProperty>(LeaderFollow->GetClass(), TEXT("bProjectLeaderTrajectoryToNavigation"))
		->SetPropertyValue_InContainer(LeaderFollow, false);
	LeaderFollow->SetAsLeader();
	Leader->SetActorLocation(FVector(400.0f, 0.0f, 0.0f));
	LeaderFollow->TickComponent(0.1f, LEVELTICK_All, nullptr);
	FindFProperty<FBoolProperty>(LeaderFollow->GetClass(), TEXT("bLeaderConsideredMoving"))->SetPropertyValue_InContainer(LeaderFollow, false);
	Follow->SetAsFollower(Leader, 0);
	Pawn->SetActorLocation(FVector(180.0f, -70.0f, 0.0f));
	FPartyFollowTarget Rest;
	Follow->GetFollowTarget(Rest);
	TestEqual(TEXT("The actual source accepts the existing idle ellipse"), Follow->GetFollowState(), EPartyFollowState::Settled);
	TestTrue(TEXT("The source explicitly distinguishes a resting hold from waiting"), Rest.bIsInRestArea);
	Controller->Possess(Pawn);
	// This controlled world has no floor; set the grounded baseline explicitly.
	Pawn->GetCharacterMovement()->MovementMode = MOVE_Walking;
	Pawn->GetCharacterMovement()->Velocity = FVector(100.0f, 0.0f, 0.0f);
	FStateTreeInstanceData Instance;
	FStateTreeExecutionContext Context(*Controller, *Tree, Instance);
	Context.SetContextDataByName(TEXT("AIController"), FStateTreeDataView(Controller));
	Context.SetContextDataByName(TEXT("Actor"), FStateTreeDataView(Pawn));
	Context.Start();
	Context.Tick(0.1f);
	TestTrue(TEXT("A resting hold still waits for physical slowing"), Context.GetActiveStateNames().Contains(TEXT("AwaitingArrival")));
	Pawn->GetCharacterMovement()->Velocity = FVector::ZeroVector;
	Context.Tick(0.1f);
	TestTrue(TEXT("A stationary accepted rest area notifies through the real source and mover"),
		Context.GetActiveStateNames().Contains(TEXT("ArrivedOnce")));
	Context.Tick(0.1f);
	TestTrue(TEXT("An ongoing resting hold does not repeat the delegate"), Context.GetActiveStateNames().Contains(TEXT("ArrivedOnce")));
	Context.Stop();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStateTreeAIFollowNavigationRecovery, "IronicRPG.RPGAI.StateTree.FollowNavigationRecovery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStateTreeAIFollowNavigationRecovery::RunTest(const FString& Parameters)
{
	FStateTreeAIWorld Fixture;
	UStateTree* Tree = MakeFollowTree(*this, false, false, false, 0.5f);
	if (!Tree) { return false; }
	auto* Controller = Fixture.World->SpawnActor<AStateTreeAIMoveProbeController>(Fixture.SpawnParameters);
	auto* Pawn = Fixture.World->SpawnActor<ACharacter>(Fixture.SpawnParameters);
	auto* Leader = Fixture.World->SpawnActor<ACharacter>(Fixture.SpawnParameters);
	auto* Follow = AddFollow(Pawn);
	auto* LeaderFollow = AddFollow(Leader);
	FindFProperty<FBoolProperty>(LeaderFollow->GetClass(), TEXT("bProjectLeaderTrajectoryToNavigation"))->SetPropertyValue_InContainer(LeaderFollow, false);
	Leader->SetActorLocation(FVector(400.0f, 0.0f, 0.0f));
	LeaderFollow->SetAsLeader();
	Follow->SetAsFollower(Leader, 0);
	Controller->Possess(Pawn);
	FStateTreeInstanceData Instance;
	FStateTreeExecutionContext Context(*Controller, *Tree, Instance);
	Context.SetContextDataByName(TEXT("AIController"), FStateTreeDataView(Controller));
	Context.SetContextDataByName(TEXT("Actor"), FStateTreeDataView(Pawn));
	TestEqual(TEXT("Missing NavMesh waits without failing Follow"), Context.Start(), EStateTreeRunStatus::Running);
	TestEqual(TEXT("No unresolved destination is submitted"), Controller->MoveRequestCount, 0);
	TestEqual(TEXT("Repeated projection failures keep the same execution alive"), Context.Tick(0.2f), EStateTreeRunStatus::Running);
	FindFProperty<FBoolProperty>(Follow->GetClass(), TEXT("bProjectTargetsToNavigation"))->SetPropertyValue_InContainer(Follow, false);
	TestEqual(TEXT("An available target resumes without reentering Follow"), Context.Tick(0.2f), EStateTreeRunStatus::Running);
	TestEqual(TEXT("Recovery starts exactly one move"), Controller->MoveRequestCount, 1);
	LeaderFollow->DisablePartyFollow();
	TestEqual(TEXT("A lost leader still fails instead of retrying forever"), Context.Tick(0.2f), EStateTreeRunStatus::Failed);
	Context.Stop();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStateTreeAIFollowTrajectoryAndFallback, "IronicRPG.RPGAI.StateTree.FollowTrajectoryAndFallback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStateTreeAIFollowTrajectoryAndFallback::RunTest(const FString& Parameters)
{
	FStateTreeAIWorld Fixture;
	auto* Pawn = Fixture.World->SpawnActor<ACharacter>(Fixture.SpawnParameters);
	auto* Leader = Fixture.World->SpawnActor<ACharacter>(Fixture.SpawnParameters);
	auto* LeaderFollow = AddFollow(Leader);
	auto* Follow = NewObject<UPartyFollowNavigationProbeComponent>(Pawn);
	Pawn->AddInstanceComponent(Follow);
	Follow->RegisterComponent();
	FindFProperty<FBoolProperty>(LeaderFollow->GetClass(), TEXT("bProjectLeaderTrajectoryToNavigation"))->SetPropertyValue_InContainer(LeaderFollow, false);
	Pawn->SetActorLocation(FVector(-400.0f, 0.0f, 0.0f));
	LeaderFollow->SetAsLeader();
	Follow->SetAsFollower(Leader, 0);
	Leader->SetActorLocation(FVector(300.0f, 0.0f, 0.0f));
	LeaderFollow->TickComponent(0.1f, LEVELTICK_All, nullptr);
	const int32 RecordedPoints = LeaderFollow->GetTrajectoryPoints().Num();
	Leader->SetActorLocation(FVector(325.0f, 0.0f, 0.0f));
	LeaderFollow->TickComponent(0.1f, LEVELTICK_All, nullptr);
	FPartyFollowTarget Target;
	TestTrue(TEXT("A moving trajectory resolves"), Follow->GetFollowTarget(Target));
	TestEqual(TEXT("The unsampled tail advances the longitudinal goal"), Target.TrajectoryLocation.X, 165.0);
	TestEqual(TEXT("The tail does not add a point below the recording threshold"), LeaderFollow->GetTrajectoryPoints().Num(), RecordedPoints);
	Follow->bBlockBand = true;
	Follow->BlockedX = Target.TrajectoryLocation.X;
	Follow->ProjectionCalls = 0;
	TestTrue(TEXT("A blocked lateral row resolves along the recorded route"), Follow->GetFollowTarget(Target));
	TestEqual(TEXT("Fallback remains a movement command"), Target.Mode, EPartyFollowTargetMode::Move);
	TestEqual(TEXT("Fallback compresses to the center line"), Target.AppliedLateralOffset, 0.0f);
	TestTrue(TEXT("Fallback leaves the blocked longitudinal row"), FMath::Abs(Target.Location.X - Follow->BlockedX) >= 30.0);
	TestTrue(TEXT("Candidate search has a fixed upper bound"), Follow->ProjectionCalls <= 9);
	Follow->bRejectAll = true;
	TestTrue(TEXT("Total navigation loss publishes a retry command"), Follow->GetFollowTarget(Target));
	TestEqual(TEXT("Total failure is not mistaken for Hold or Move"), Target.Mode, EPartyFollowTargetMode::RetryNavigation);
	Pawn->SetActorLocation(Leader->GetActorLocation() - FVector(50.0f, 0.0f, 0.0f));
	TestTrue(TEXT("Avoidance failure remains retryable"), Follow->GetFollowTarget(Target));
	TestEqual(TEXT("Failed avoidance does not report a valid stationary Avoid goal"), Target.Mode, EPartyFollowTargetMode::RetryNavigation);
	Follow->bRejectAll = false;
	Follow->bBlockBand = false;
	TestTrue(TEXT("Avoidance resolves after navigation recovers"), Follow->GetFollowTarget(Target));
	TestEqual(TEXT("Recovered avoidance publishes a real goal"), Target.Mode, EPartyFollowTargetMode::Avoid);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStateTreeAIFollowMovingSampling, "IronicRPG.RPGAI.StateTree.FollowMovingSampling",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStateTreeAIFollowMovingSampling::RunTest(const FString& Parameters)
{
	FStateTreeAIWorld Fixture;
	UStateTree* Tree = MakeFollowTree(*this, false, false, false, 0.5f);
	if (!Tree) { return false; }
	auto* Controller = Fixture.World->SpawnActor<AStateTreeAIMoveProbeController>(Fixture.SpawnParameters);
	auto* Pawn = Fixture.World->SpawnActor<ACharacter>(Fixture.SpawnParameters);
	auto* Leader = Fixture.World->SpawnActor<ACharacter>(Fixture.SpawnParameters);
	auto* Follow = AddFollow(Pawn);
	auto* LeaderFollow = AddFollow(Leader);
	FindFProperty<FBoolProperty>(LeaderFollow->GetClass(), TEXT("bProjectLeaderTrajectoryToNavigation"))->SetPropertyValue_InContainer(LeaderFollow, false);
	FindFProperty<FBoolProperty>(Follow->GetClass(), TEXT("bProjectTargetsToNavigation"))->SetPropertyValue_InContainer(Follow, false);
	Pawn->SetActorLocation(FVector(-400.0f, 0.0f, 0.0f));
	LeaderFollow->SetAsLeader();
	Leader->SetActorLocation(FVector(400.0f, 0.0f, 0.0f));
	LeaderFollow->TickComponent(0.1f, LEVELTICK_All, nullptr);
	Follow->SetAsFollower(Leader, 0);
	Controller->Possess(Pawn);
	FStateTreeInstanceData Instance;
	FStateTreeExecutionContext Context(*Controller, *Tree, Instance);
	Context.SetContextDataByName(TEXT("AIController"), FStateTreeDataView(Controller));
	Context.SetContextDataByName(TEXT("Actor"), FStateTreeDataView(Pawn));
	Context.Start();
	FStateTreeFindFollowLocationInstanceData* Data = nullptr;
	for (int32 Index = 0; Index < Instance.Num(); ++Index)
	{
		if (!Instance.IsObject(Index) && Instance.GetMutableStruct(Index).GetScriptStruct() == FStateTreeFindFollowLocationInstanceData::StaticStruct())
		{
			Data = Instance.GetMutableStruct(Index).GetPtr<FStateTreeFindFollowLocationInstanceData>();
		}
	}
	if (!TestNotNull(TEXT("The production target sampler is running"), Data)) { Context.Stop(); return false; }
	TestEqual(TEXT("The slow authored sample interval is retained"), Data->UpdateInterval, 0.5f);
	TestEqual(TEXT("Initial trajectory goal"), Data->Target.TrajectoryLocation.X, 240.0);
	Leader->SetActorLocation(FVector(430.0f, 0.0f, 0.0f));
	LeaderFollow->TickComponent(0.1f, LEVELTICK_All, nullptr);
	Context.Tick(0.1f);
	TestEqual(TEXT("Moving goals refresh within 0.1s despite a 0.5s authored interval"), Data->Target.TrajectoryLocation.X, 270.0);
	Context.Stop();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStateTreeAIFollowSideAssignment, "IronicRPG.RPGAI.StateTree.FollowSideAssignment",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStateTreeAIFollowSideAssignment::RunTest(const FString& Parameters)
{
	for (const float Yaw : { 0.0f, 90.0f, 180.0f })
	{
		for (const bool bLeftQueriesFirst : { true, false })
		{
			FStateTreeAIWorld Fixture;
			auto* Leader = Fixture.World->SpawnActor<ACharacter>(Fixture.SpawnParameters);
			Leader->SetActorRotation(FRotator(0.0f, Yaw, 0.0f));
			auto* LeaderFollow = AddFollow(Leader);
			FindFProperty<FBoolProperty>(LeaderFollow->GetClass(), TEXT("bProjectLeaderTrajectoryToNavigation"))
				->SetPropertyValue_InContainer(LeaderFollow, false);
			LeaderFollow->SetAsLeader();
			auto* LeftPawn = Fixture.World->SpawnActor<ACharacter>(Fixture.SpawnParameters);
			auto* RightPawn = Fixture.World->SpawnActor<ACharacter>(Fixture.SpawnParameters);
			const auto AddProbe = [](APawn* Pawn)
			{
				auto* Follow = NewObject<UPartyFollowNavigationProbeComponent>(Pawn);
				Pawn->AddInstanceComponent(Follow);
				Follow->RegisterComponent();
				return Follow;
			};
			auto* Left = AddProbe(LeftPawn);
			auto* Right = AddProbe(RightPawn);
			// Both members are on the new leader's right; compare their lateral rank, not just the sign.
			LeftPawn->SetActorLocation(-Leader->GetActorForwardVector() * 240.0f + Leader->GetActorRightVector() * 50.0f);
			RightPawn->SetActorLocation(-Leader->GetActorForwardVector() * 400.0f + Leader->GetActorRightVector() * 140.0f);
			const TArray<AActor*> Members = { RightPawn, Leader, LeftPawn };
			UE::IronicRPG::PartyFollow::ConfigureFormation(Leader, Members, false);
			TestEqual(TEXT("The more-left member receives the left assignment even when both start on the right"),
				Left->GetPreferredSide(), EPartyFollowSide::Left);
			TestEqual(TEXT("The more-right member receives the right assignment"), Right->GetPreferredSide(), EPartyFollowSide::Right);
			FPartyFollowTarget LeftTarget;
			FPartyFollowTarget RightTarget;
			if (bLeftQueriesFirst)
			{
				Left->GetFollowTarget(LeftTarget);
				Right->GetFollowTarget(RightTarget);
			}
			else
			{
				Right->GetFollowTarget(RightTarget);
				Left->GetFollowTarget(LeftTarget);
			}
			TestTrue(TEXT("The assigned left member retains the left destination regardless of query order"), LeftTarget.AppliedLateralOffset < 0.0f);
			TestTrue(TEXT("The assigned right member retains the right destination regardless of query order"), RightTarget.AppliedLateralOffset > 0.0f);
			LeftPawn->SetActorLocation(Leader->GetActorLocation() + Leader->GetActorRightVector() * 50.0f);
			Left->GetFollowTarget(LeftTarget);
			LeftPawn->SetActorLocation(-Leader->GetActorForwardVector() * 240.0f + Leader->GetActorRightVector() * 50.0f);
			Left->GetFollowTarget(LeftTarget);
			Right->GetFollowTarget(RightTarget);
			TestTrue(TEXT("A close avoidance pass does not exchange the formation sides"),
				LeftTarget.AppliedLateralOffset < 0.0f && RightTarget.AppliedLateralOffset > 0.0f);
			if (Yaw == 0.0f)
			{
				Left->bRejectNegativeY = true;
				Left->GetFollowTarget(LeftTarget);
				Right->GetFollowTarget(RightTarget);
				TestEqual(TEXT("An unavailable assigned side compresses to the center"), LeftTarget.AppliedLateralOffset, 0.0f);
				TestTrue(TEXT("A compressed member cannot take the peer's side"), RightTarget.AppliedLateralOffset > 0.0f);
				Left->bRejectNegativeY = false;
				Left->GetFollowTarget(LeftTarget);
				TestTrue(TEXT("Navigation recovery restores the original assigned side"), LeftTarget.AppliedLateralOffset < 0.0f);
			}
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStateTreeAIFollowControlHandoffSides, "IronicRPG.RPGAI.StateTree.FollowControlHandoffSides",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStateTreeAIFollowControlHandoffSides::RunTest(const FString& Parameters)
{
	for (const float Yaw : { 0.0f, 90.0f, 180.0f })
	{
		FStateTreeAIWorld Fixture;
		const auto SpawnMember = [&]()
		{
			auto* Pawn = Fixture.World->SpawnActor<ACharacter>(Fixture.SpawnParameters);
			auto* Follow = NewObject<UPartyFollowNavigationProbeComponent>(Pawn);
			Pawn->AddInstanceComponent(Follow);
			Follow->RegisterComponent();
			FindFProperty<FBoolProperty>(Follow->GetClass(), TEXT("bProjectLeaderTrajectoryToNavigation"))->SetPropertyValue_InContainer(Follow, false);
			return Follow;
		};
		auto* A = SpawnMember();
		auto* B = SpawnMember();
		auto* C = SpawnMember();
		A->GetOwner()->SetActorRotation(FRotator(0.0f, Yaw, 0.0f));
		const FVector Forward = A->GetOwner()->GetActorForwardVector();
		const FVector Right = A->GetOwner()->GetActorRightVector();
		B->GetOwner()->SetActorLocation(-Forward * 240.0f + Right * 50.0f);
		C->GetOwner()->SetActorLocation(-Forward * 400.0f + Right * 140.0f);
		auto* WithoutFollow = Fixture.World->SpawnActor<ACharacter>(Fixture.SpawnParameters);
		const TArray<AActor*> Members = { C->GetOwner(), WithoutFollow, A->GetOwner(), B->GetOwner(), B->GetOwner() };
		UE::IronicRPG::PartyFollow::ConfigureFormation(A->GetOwner(), Members, true);
		TestEqual(TEXT("Nearest follower keeps its longitudinal order"), B->GetDesiredFollowDistance(), 160.0f);
		TestEqual(TEXT("Farther follower keeps the next longitudinal order"), C->GetDesiredFollowDistance(), 230.0f);
		FPartyFollowTarget Before;
		B->GetFollowTarget(Before);
		TestEqual(TEXT("A new formation still waits for leader movement"), Before.Mode, EPartyFollowTargetMode::Hold);
		A->GetOwner()->SetActorLocation(Forward * 40.0f);
		A->TickComponent(0.1f, LEVELTICK_All, nullptr);
		B->GetFollowTarget(Before);
		TestTrue(TEXT("The initial formation has a left follower"), Before.AppliedLateralOffset < 0.0f);

		B->GetOwner()->SetActorRotation(FRotator(0.0f, Yaw + 90.0f, 0.0f));
		UE::IronicRPG::PartyFollow::ConfigureFormation(B->GetOwner(), Members, true);
		TestEqual(TEXT("The selected member becomes leader"), B->GetFollowRole(), EPartyFollowRole::Leader);
		TestEqual(TEXT("The former leader becomes a follower"), A->GetFollowRole(), EPartyFollowRole::Follower);
		TestEqual(TEXT("Old leader is left relative to the new leader's facing"), A->GetPreferredSide(), EPartyFollowSide::Left);
		TestEqual(TEXT("Remaining member is right relative to the new leader's facing"), C->GetPreferredSide(), EPartyFollowSide::Right);
		B->GetOwner()->SetActorLocation(B->GetOwner()->GetActorLocation() + B->GetOwner()->GetActorForwardVector() * 40.0f);
		B->TickComponent(0.1f, LEVELTICK_All, nullptr);
		FPartyFollowTarget OldLeaderTarget;
		FPartyFollowTarget RemainingTarget;
		C->GetFollowTarget(RemainingTarget);
		A->GetFollowTarget(OldLeaderTarget);
		TestTrue(TEXT("Both sides survive activation in reverse query order"),
			OldLeaderTarget.AppliedLateralOffset < 0.0f && RemainingTarget.AppliedLateralOffset > 0.0f);
		UE::IronicRPG::PartyFollow::ConfigureFormation(A->GetOwner(), Members, true);
		FPartyFollowTarget Returned;
		B->GetFollowTarget(Returned);
		TestEqual(TEXT("Switching back recomputes the spatial side"), B->GetPreferredSide(), EPartyFollowSide::Left);
		TestEqual(TEXT("A repeated handoff still holds before activation"), Returned.Mode, EPartyFollowTargetMode::Hold);
		TestTrue(TEXT("Switching back invalidates the original formation revision"), Returned.ConfigurationRevision != Before.ConfigurationRevision);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStateTreeAIFollowHandoffDeparture, "IronicRPG.RPGAI.StateTree.FollowHandoffDeparture",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStateTreeAIFollowHandoffDeparture::RunTest(const FString& Parameters)
{
	for (const float Yaw : { 0.0f, 90.0f, 180.0f })
	{
		for (const float Turn : { -90.0f, 90.0f })
		{
			for (const bool bOldLeaderFirst : { true, false })
			{
				FStateTreeAIWorld Fixture;
				const auto SpawnMember = [&]()
				{
					auto* Pawn = Fixture.World->SpawnActor<ACharacter>(Fixture.SpawnParameters);
					auto* Follow = NewObject<UPartyFollowNavigationProbeComponent>(Pawn);
					Pawn->AddInstanceComponent(Follow);
					Follow->RegisterComponent();
					FindFProperty<FBoolProperty>(Follow->GetClass(), TEXT("bProjectLeaderTrajectoryToNavigation"))
						->SetPropertyValue_InContainer(Follow, false);
					return Follow;
				};
				auto* A = SpawnMember();
				auto* B = SpawnMember();
				auto* C = SpawnMember();
				B->GetOwner()->SetActorRotation(FRotator(0.0f, Yaw, 0.0f));
				const FVector Facing = B->GetOwner()->GetActorForwardVector();
				const FVector FacingRight = B->GetOwner()->GetActorRightVector();
				A->GetOwner()->SetActorLocation(Facing * 290.0f + FacingRight * 100.0f);
				C->GetOwner()->SetActorLocation(-Facing * 300.0f - FacingRight * 100.0f);
				const TArray<AActor*> Members = { A->GetOwner(), B->GetOwner(), C->GetOwner() };
				UE::IronicRPG::PartyFollow::ConfigureFormation(A->GetOwner(), Members, false);
				UE::IronicRPG::PartyFollow::ConfigureFormation(B->GetOwner(), Members, true);
				FPartyFollowTarget ATarget;
				FPartyFollowTarget CTarget;
				const auto Query = [&]()
				{
					if (bOldLeaderFirst) { A->GetFollowTarget(ATarget); C->GetFollowTarget(CTarget); }
					else { C->GetFollowTarget(CTarget); A->GetFollowTarget(ATarget); }
				};
				Query();
				TestEqual(TEXT("The former leader waits during handoff"), ATarget.Mode, EPartyFollowTargetMode::Hold);
				TestEqual(TEXT("The other member also waits during handoff"), CTarget.Mode, EPartyFollowTargetMode::Hold);
				const FVector Departure = FRotator(0.0f, Yaw + Turn, 0.0f).Vector();
				const FVector DepartureRight = FVector::CrossProduct(FVector::UpVector, Departure);
				const float ExpectedRank = FVector::DotProduct(A->GetOwner()->GetActorLocation() - C->GetOwner()->GetActorLocation(), DepartureRight);
				if (!bOldLeaderFirst)
				{
					FindFProperty<FFloatProperty>(B->GetClass(), TEXT("TrajectorySampleDistance"))->SetPropertyValue_InContainer(B, 5.0f);
				}
				uint32 ActiveRevision = 0;
				// Include a sub-threshold first step before activation, then grow beyond both follow distances.
				for (const float Distance : { 10.0f, 40.0f, 180.0f, 260.0f, 360.0f })
				{
					B->GetOwner()->SetActorLocation(Departure * Distance);
					B->TickComponent(0.05f, LEVELTICK_All, nullptr);
					Query();
					if (Distance < 30.0f) { continue; }
					if (ActiveRevision == 0) { ActiveRevision = ATarget.ConfigurationRevision; }
					TestEqual(TEXT("Activation assigns the formation only once"), ATarget.ConfigurationRevision, ActiveRevision);
					TestEqual(TEXT("The old leader has a movement destination after departure"), ATarget.Mode, EPartyFollowTargetMode::Move);
					TestEqual(TEXT("The other follower has a movement destination after departure"), CTarget.Mode, EPartyFollowTargetMode::Move);
					TestTrue(TEXT("Handoff departure preserves physical left/right rank through short-history growth"),
						ExpectedRank * FVector::DotProduct(ATarget.Location - CTarget.Location, DepartureRight) > 1.0f);
					TestTrue(TEXT("Both followers sample a frame aligned with the actual departure"),
						FVector::DotProduct(ATarget.TrajectoryRight, DepartureRight) > 0.99f &&
						FVector::DotProduct(CTarget.TrajectoryRight, DepartureRight) > 0.99f);
				}
				B->GetOwner()->SetActorLocation(Departure * 250.0f);
				B->TickComponent(0.05f, LEVELTICK_All, nullptr);
				Query();
				TestTrue(TEXT("A later reversal retains the finalized physical side rank"),
					ExpectedRank * FVector::DotProduct(ATarget.Location - CTarget.Location, DepartureRight) > 1.0f);
				TestEqual(TEXT("A later reversal does not assign sides again"), ATarget.ConfigurationRevision, ActiveRevision);
			}
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStateTreeAIFollowHandoffActivationLifecycle, "IronicRPG.RPGAI.StateTree.FollowHandoffActivationLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStateTreeAIFollowHandoffActivationLifecycle::RunTest(const FString& Parameters)
{
	FStateTreeAIWorld Fixture;
	const auto SpawnMember = [&]()
	{
		auto* Pawn = Fixture.World->SpawnActor<ACharacter>(Fixture.SpawnParameters);
		auto* Follow = NewObject<UPartyFollowNavigationProbeComponent>(Pawn);
		Pawn->AddInstanceComponent(Follow);
		Follow->RegisterComponent();
		FindFProperty<FBoolProperty>(Follow->GetClass(), TEXT("bProjectLeaderTrajectoryToNavigation"))
			->SetPropertyValue_InContainer(Follow, false);
		return Follow;
	};
	auto* Leader = SpawnMember();
	auto* A = SpawnMember();
	auto* C = SpawnMember();
	A->GetOwner()->SetActorLocation(FVector(600.0f, 100.0f, 0.0f));
	C->GetOwner()->SetActorLocation(FVector(-600.0f, -100.0f, 0.0f));
	const TArray<AActor*> Members = { Leader->GetOwner(), A->GetOwner(), C->GetOwner() };
	UE::IronicRPG::PartyFollow::ConfigureFormation(Leader->GetOwner(), Members, true);
	FPartyFollowTarget BeforeA;
	FPartyFollowTarget BeforeC;
	A->GetFollowTarget(BeforeA);
	C->GetFollowTarget(BeforeC);
	TestEqual(TEXT("A separated member can catch up before activation"), BeforeA.Mode, EPartyFollowTargetMode::Move);
	TestEqual(TEXT("Both provisional side claims can be acquired before activation"), BeforeC.Mode, EPartyFollowTargetMode::Move);
	Leader->GetOwner()->SetActorLocation(FVector(0.0f, 40.0f, 0.0f));
	Leader->TickComponent(0.05f, LEVELTICK_All, nullptr);
	FPartyFollowTarget AfterA;
	FPartyFollowTarget AfterC;
	C->GetFollowTarget(AfterC);
	A->GetFollowTarget(AfterA);
	TestTrue(TEXT("Activation invalidates both provisional movement revisions"),
		AfterA.ConfigurationRevision != BeforeA.ConfigurationRevision && AfterC.ConfigurationRevision != BeforeC.ConfigurationRevision);
	TestTrue(TEXT("Old claims cannot override the new common assignment"),
		AfterA.AppliedLateralOffset < 0.0f && AfterC.AppliedLateralOffset > 0.0f);
	TestTrue(TEXT("Catch-up destinations retain physical rank in the departure frame"), AfterA.Location.X > AfterC.Location.X);

	UE::IronicRPG::PartyFollow::ConfigureFormation(Leader->GetOwner(), Members, true);
	auto* OtherLeader = SpawnMember();
	OtherLeader->SetAsLeader();
	C->SetAsFollower(OtherLeader->GetOwner(), 0);
	C->SetPreferredSide(EPartyFollowSide::Right);
	C->GetFollowTarget(BeforeC);
	Leader->GetOwner()->SetActorLocation(FVector(40.0f, 40.0f, 0.0f));
	Leader->TickComponent(0.05f, LEVELTICK_All, nullptr);
	C->GetFollowTarget(AfterC);
	TestEqual(TEXT("A member reassigned before activation keeps its new side"), C->GetPreferredSide(), EPartyFollowSide::Right);
	TestEqual(TEXT("An old formation cannot change a reassigned member's revision"),
		AfterC.ConfigurationRevision, BeforeC.ConfigurationRevision);

	// Activation must also establish its frame when initial leader projection has no valid seed.
	FindFProperty<FBoolProperty>(Leader->GetClass(), TEXT("bProjectLeaderTrajectoryToNavigation"))
		->SetPropertyValue_InContainer(Leader, true);
	UE::IronicRPG::PartyFollow::ConfigureFormation(Leader->GetOwner(), Members, true);
	TestTrue(TEXT("The fixture starts with no projected leader history"), Leader->GetTrajectoryPoints().IsEmpty());
	Leader->GetOwner()->SetActorLocation(FVector(40.0f, 80.0f, 0.0f));
	Leader->TickComponent(0.05f, LEVELTICK_All, nullptr);
	FindFProperty<FBoolProperty>(Leader->GetClass(), TEXT("bProjectLeaderTrajectoryToNavigation"))
		->SetPropertyValue_InContainer(Leader, false);
	Leader->TickComponent(0.05f, LEVELTICK_All, nullptr);
	A->GetFollowTarget(AfterA);
	C->GetFollowTarget(AfterC);
	TestTrue(TEXT("Navigation recovery seeds the finalized departure frame"),
		FVector::DotProduct(AfterA.TrajectoryRight, -FVector::ForwardVector) > 0.99f &&
		FVector::DotProduct(AfterC.TrajectoryRight, -FVector::ForwardVector) > 0.99f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStateTreeAIFollowLeaderReversal, "IronicRPG.RPGAI.StateTree.FollowLeaderReversal",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStateTreeAIFollowLeaderReversal::RunTest(const FString& Parameters)
{
	for (const float Yaw : { 0.0f, 90.0f, 180.0f })
	{
		for (const bool bLeftFirst : { true, false })
		{
			FStateTreeAIWorld Fixture;
			const auto SpawnMember = [&]()
			{
				auto* Pawn = Fixture.World->SpawnActor<ACharacter>(Fixture.SpawnParameters);
				auto* Follow = NewObject<UPartyFollowNavigationProbeComponent>(Pawn);
				Pawn->AddInstanceComponent(Follow);
				Follow->RegisterComponent();
				FindFProperty<FBoolProperty>(Follow->GetClass(), TEXT("bProjectLeaderTrajectoryToNavigation"))
					->SetPropertyValue_InContainer(Follow, false);
				return Follow;
			};
			auto* Leader = SpawnMember();
			auto* Left = SpawnMember();
			auto* Right = SpawnMember();
			Leader->GetOwner()->SetActorRotation(FRotator(0.0f, Yaw, 0.0f));
			const FVector Forward = Leader->GetOwner()->GetActorForwardVector();
			const FVector InitialRight = Leader->GetOwner()->GetActorRightVector();
			Left->GetOwner()->SetActorLocation(-Forward * 160.0f - InitialRight * 70.0f);
			Right->GetOwner()->SetActorLocation(-Forward * 230.0f + InitialRight * 70.0f);
			const TArray<AActor*> Members = { Leader->GetOwner(), Left->GetOwner(), Right->GetOwner() };
			UE::IronicRPG::PartyFollow::ConfigureFormation(Leader->GetOwner(), Members, false);
			FPartyFollowTarget LeftTarget;
			FPartyFollowTarget RightTarget;
			const auto Query = [&]()
			{
				if (bLeftFirst) { Left->GetFollowTarget(LeftTarget); Right->GetFollowTarget(RightTarget); }
				else { Right->GetFollowTarget(RightTarget); Left->GetFollowTarget(LeftTarget); }
			};
			for (int32 X = 30; X <= 900; X += 30)
			{
				Leader->GetOwner()->SetActorLocation(Forward * X);
				Leader->TickComponent(0.05f, LEVELTICK_All, nullptr);
				Query();
				if (LeftTarget.Mode == EPartyFollowTargetMode::Move) { Left->GetOwner()->SetActorLocation(LeftTarget.Location); }
				if (RightTarget.Mode == EPartyFollowTargetMode::Move) { Right->GetOwner()->SetActorLocation(RightTarget.Location); }
			}
			TestTrue(TEXT("The forward run establishes the left physical lane"), FVector::DotProduct(LeftTarget.Location, InitialRight) < -60.0f);
			TestTrue(TEXT("The forward run establishes the right physical lane"), FVector::DotProduct(RightTarget.Location, InitialRight) > 60.0f);
			const uint32 Revision = LeftTarget.ConfigurationRevision;
			Leader->GetOwner()->SetActorRotation(FRotator(0.0f, Yaw + 180.0f, 0.0f));
			bool bSawWaiting = false;
			bool bSawAvoidance = false;
			// Keep followers at their settled locations while the leader passes between them.
			for (int32 X = 870; X >= 390; X -= 30)
			{
				Leader->GetOwner()->SetActorLocation(Forward * X);
				Leader->TickComponent(0.05f, LEVELTICK_All, nullptr);
				Query();
				bSawWaiting |= LeftTarget.Mode == EPartyFollowTargetMode::Hold || RightTarget.Mode == EPartyFollowTargetMode::Hold;
				bSawAvoidance |= LeftTarget.Mode == EPartyFollowTargetMode::Avoid || RightTarget.Mode == EPartyFollowTargetMode::Avoid;
			}
			TestTrue(TEXT("The replay includes the near-leader waiting state"), bSawWaiting);
			TestTrue(TEXT("The replay includes the leader passing within avoidance distance"), bSawAvoidance);
			TestEqual(TEXT("The same leader and formation remain active"), LeftTarget.ConfigurationRevision, Revision);
			TestEqual(TEXT("The left follower resumes movement after the pass"), LeftTarget.Mode, EPartyFollowTargetMode::Move);
			TestEqual(TEXT("The right follower resumes movement after the pass"), RightTarget.Mode, EPartyFollowTargetMode::Move);
			TestTrue(TEXT("Reversal must not send the left follower across the center line"),
				FVector::DotProduct(LeftTarget.Location, InitialRight) < -60.0f);
			TestTrue(TEXT("Reversal must not send the right follower across the center line"),
				FVector::DotProduct(RightTarget.Location, InitialRight) > 60.0f);
			TestTrue(TEXT("The raw travel direction really reversed"), FVector::DotProduct(LeftTarget.TrajectoryTangent, Forward) < -0.99f);
			TestTrue(TEXT("Both longitudinal slots use the same continuous lateral orientation"),
				FVector::DotProduct(LeftTarget.TrajectoryRight, RightTarget.TrajectoryRight) > 0.99f);
			Leader->GetOwner()->SetActorRotation(FRotator(0.0f, Yaw, 0.0f));
			for (int32 X = 420; X <= 1200; X += 30)
			{
				Leader->GetOwner()->SetActorLocation(Forward * X);
				Leader->TickComponent(0.05f, LEVELTICK_All, nullptr);
				Query();
			}
			TestTrue(TEXT("Repeated reversals and trimmed history keep the physical lanes"),
				FVector::DotProduct(LeftTarget.Location, InitialRight) < -60.0f &&
				FVector::DotProduct(RightTarget.Location, InitialRight) > 60.0f);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStateTreeAIFollowTrajectoryFrames, "IronicRPG.RPGAI.StateTree.FollowTrajectoryFrames",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStateTreeAIFollowTrajectoryFrames::RunTest(const FString& Parameters)
{
	for (const float Yaw : { 0.0f, 37.0f, 90.0f, 180.0f })
	{
		FStateTreeAIWorld Fixture;
		const auto SpawnMember = [&]()
		{
			auto* Pawn = Fixture.World->SpawnActor<ACharacter>(Fixture.SpawnParameters);
			auto* Follow = NewObject<UPartyFollowNavigationProbeComponent>(Pawn);
			Pawn->AddInstanceComponent(Follow);
			Follow->RegisterComponent();
			FindFProperty<FBoolProperty>(Follow->GetClass(), TEXT("bProjectLeaderTrajectoryToNavigation"))
				->SetPropertyValue_InContainer(Follow, false);
			return Follow;
		};
		auto* Leader = SpawnMember();
		auto* Left = SpawnMember();
		auto* Right = SpawnMember();
		Leader->GetOwner()->SetActorRotation(FRotator(0.0f, Yaw, 0.0f));
		const FVector Forward = Leader->GetOwner()->GetActorForwardVector();
		const FVector InitialRight = Leader->GetOwner()->GetActorRightVector();
		const auto Position = [&](float X, float Y) { return Forward * X + InitialRight * Y; };
		Left->GetOwner()->SetActorLocation(Position(-500.0f, -70.0f));
		Right->GetOwner()->SetActorLocation(Position(-500.0f, 70.0f));
		const TArray<AActor*> Members = { Leader->GetOwner(), Left->GetOwner(), Right->GetOwner() };
		UE::IronicRPG::PartyFollow::ConfigureFormation(Leader->GetOwner(), Members, false);
		// Fix sampling distances explicitly; equal actor distances may change longitudinal order after rotation.
		FindFProperty<FFloatProperty>(Left->GetClass(), TEXT("BaseFollowDistance"))->SetPropertyValue_InContainer(Left, 0.0f);
		FindFProperty<FFloatProperty>(Left->GetClass(), TEXT("FollowDistanceStep"))->SetPropertyValue_InContainer(Left, 0.0f);
		FindFProperty<FFloatProperty>(Right->GetClass(), TEXT("BaseFollowDistance"))->SetPropertyValue_InContainer(Right, 70.0f);
		FindFProperty<FFloatProperty>(Right->GetClass(), TEXT("FollowDistanceStep"))->SetPropertyValue_InContainer(Right, 0.0f);
		Leader->GetOwner()->SetActorLocation(Position(300.0f, 0.0f));
		Leader->TickComponent(0.05f, LEVELTICK_All, nullptr);
		const int32 PointsBeforeTail = Leader->GetTrajectoryPoints().Num();
		Leader->GetOwner()->SetActorLocation(Position(290.0f, 0.0f));
		Leader->TickComponent(0.05f, LEVELTICK_All, nullptr);
		FPartyFollowTarget LeftTarget;
		FPartyFollowTarget RightTarget;
		Right->GetFollowTarget(RightTarget);
		Left->GetFollowTarget(LeftTarget);
		TestEqual(TEXT("A reversed short tail is not recorded prematurely"), Leader->GetTrajectoryPoints().Num(), PointsBeforeTail);
		TestTrue(TEXT("Two slots on oppositely directed segments retain their physical lanes"),
			FVector::DotProduct(LeftTarget.Location, InitialRight) < -60.0f && FVector::DotProduct(RightTarget.Location, InitialRight) > 60.0f);
		TestTrue(TEXT("The two slots really sample opposite travel directions"),
			FVector::DotProduct(LeftTarget.TrajectoryTangent, Forward) < -0.99f && FVector::DotProduct(RightTarget.TrajectoryTangent, Forward) > 0.99f);
		Leader->GetOwner()->SetActorLocation(Position(260.0f, 0.0f));
		Leader->TickComponent(0.05f, LEVELTICK_All, nullptr);
		const FPartyTrajectoryPoint& Reversed = Leader->GetTrajectoryPoints().Last();
		TestTrue(TEXT("Recorded reversal geometry and lateral orientation remain independent"),
			FVector::DotProduct(Reversed.Tangent, Forward) < -0.99f && FVector::DotProduct(Reversed.LateralRight, InitialRight) > 0.99f);

		// Normal corners still rotate the formation; only a reversal of the frame's sign is suppressed.
		Leader->GetOwner()->SetActorLocation(FVector::ZeroVector);
		Leader->ResetTrajectory();
		Leader->GetOwner()->SetActorLocation(Position(300.0f, 0.0f));
		Leader->TickComponent(0.05f, LEVELTICK_All, nullptr);
		Leader->GetOwner()->SetActorLocation(Position(300.0f, 300.0f));
		Leader->TickComponent(0.05f, LEVELTICK_All, nullptr);
		Left->GetFollowTarget(LeftTarget);
		Right->GetFollowTarget(RightTarget);
		TestTrue(TEXT("A ninety-degree corner rotates the lateral frame with the route"),
			FVector::DotProduct(LeftTarget.TrajectoryRight, -Forward) > 0.99f);
		TestTrue(TEXT("Corner destinations remain on opposite sides of the new route"),
			FVector::DotProduct(LeftTarget.Location, Forward) > 360.0f && FVector::DotProduct(RightTarget.Location, Forward) < 240.0f);
	}
	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStateTreeAIFollowAssetWiring, "IronicRPG.RPGAI.StateTree.FollowAssetWiring",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStateTreeAIFollowAssetWiring::RunTest(const FString& Parameters)
{
	UStateTree* Tree = LoadObject<UStateTree>(nullptr, TEXT("/Game/Characters/AI/StateTree/ST_PartyNonCombat.ST_PartyNonCombat"));
	if (!TestNotNull(TEXT("The party noncombat tree loads"), Tree)) { return false; }
	const UStateTreeEditorData* Editor = Cast<UStateTreeEditorData>(Tree->EditorData);
	if (!TestNotNull(TEXT("The party tree has editor data"), Editor)) { return false; }
	int32 FollowStates = 0;
	TFunction<void(const UStateTreeState*)> Walk = [&](const UStateTreeState* State)
	{
		int32 FindIndex = INDEX_NONE;
		for (int32 Index = 0; Index < State->Tasks.Num(); ++Index)
		{
			const FStateTreeEditorNode& Node = State->Tasks[Index];
			if (Node.Node.GetScriptStruct() == FStateTreeFindFollowLocationTask::StaticStruct()) { FindIndex = Index; }
			if (Node.Node.GetScriptStruct() != FStateTreePartyFollowTask::StaticStruct()) { continue; }
			++FollowStates;
			if (!TestTrue(TEXT("The producer precedes movement in the same persistent state"), FindIndex != INDEX_NONE)) { continue; }
			const FStateTreeEditorNode& Find = State->Tasks[FindIndex];
			const auto* Binding = Editor->GetPropertyEditorBindings()->FindBinding(FPropertyBindingPath(Node.ID, TEXT("Target")));
			TestTrue(TEXT("The mover binds the producer target"), Binding && Binding->GetSourcePath() == FPropertyBindingPath(Find.ID, TEXT("Target")));
			const auto& Settings = Node.Instance.Get<FStateTreePartyFollowInstanceData>();
			AddInfo(FString::Printf(TEXT("Follow state %s: tasks=%d, sample=%.2fs (moving<=%.2fs), repath=%.1fcm/%.2fs, early=%.1fcm/%.2fs"),
				*State->Name.ToString(), State->Tasks.Num(), Find.Instance.Get<FStateTreeFindFollowLocationInstanceData>().UpdateInterval,
				Find.Instance.Get<FStateTreeFindFollowLocationInstanceData>().MovingUpdateInterval, Settings.RepathDistance, Settings.MinRepathInterval, Settings.NearGoalRepathDistance, Settings.NearGoalRepathInterval));
		}
		for (const UStateTreeState* Child : State->Children) { Walk(Child); }
	};
	for (const UStateTreeState* Root : Editor->SubTrees) { Walk(Root); }
	TestTrue(TEXT("The production party tree contains a native follow action"), FollowStates > 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStateTreeAIPerceptionSelection, "IronicRPG.RPGAI.StateTree.PerceptionSelection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStateTreeAIPerceptionSelection::RunTest(const FString& Parameters)
{
	for (const bool bAlliedObserver : { false, true })
	{
		const FGameplayTag OwnTeam = FGameplayTag::RequestGameplayTag(bAlliedObserver ? TEXT("Team.Ally") : TEXT("Team.Enemy"));
		const FGameplayTag HostileTeam = FGameplayTag::RequestGameplayTag(bAlliedObserver ? TEXT("Team.Enemy") : TEXT("Team.Ally"));
		FStateTreeAIWorld Fixture(true);
		ARPGAIController* Controller = Fixture.World->SpawnActor<ARPGAIController>(Fixture.SpawnParameters);
		Controller->DispatchBeginPlay();
		AStateTreeAITestCharacter* Observer = Fixture.World->SpawnActor<AStateTreeAITestCharacter>(Fixture.SpawnParameters);
		AStateTreeAITestCharacter* First = Fixture.World->SpawnActor<AStateTreeAITestCharacter>(Fixture.SpawnParameters);
		AStateTreeAITestCharacter* Second = Fixture.World->SpawnActor<AStateTreeAITestCharacter>(Fixture.SpawnParameters);
		AStateTreeAITestCharacter* Friendly = Fixture.World->SpawnActor<AStateTreeAITestCharacter>(Fixture.SpawnParameters);
		AStateTreeAITestCharacter* HeardOnly = Fixture.World->SpawnActor<AStateTreeAITestCharacter>(Fixture.SpawnParameters);
		Observer->SetTeamTag(OwnTeam);
		First->SetTeamTag(HostileTeam);
		Second->SetTeamTag(HostileTeam);
		Friendly->SetTeamTag(OwnTeam);
		HeardOnly->SetTeamTag(HostileTeam);
		Controller->Possess(Observer);
		TestTrue(TEXT("Controller possesses the observer"), Controller->GetPawn() == Observer);
		TestEqual(TEXT("Configured teams are hostile"), Observer->GetTeamAttitudeTowards(static_cast<const AActor*>(First)), ETeamAttitude::Hostile);
		UFunction* AttitudeFunction = URPGTeamAgentInterface::StaticClass()->FindFunctionByName(FName(TEXT("GetTeamAttitudeTowards")));
		if (TestNotNull(TEXT("Team attitude is exposed through the interface"), AttitudeFunction))
		{
			TestTrue(TEXT("Team attitude function is Blueprint callable"), AttitudeFunction->HasAnyFunctionFlags(FUNC_BlueprintCallable));
		}
		UAIPerceptionComponent* Perception = Controller->GetPerceptionComponent();
		TestTrue(TEXT("Target perception delegate is bound"), Perception->OnTargetPerceptionUpdated.IsBound());
		TestTrue(TEXT("Target perception delegate targets this controller"), Perception->OnTargetPerceptionUpdated.Contains(Controller, FName(TEXT("OnTargetDetected"))));
		TestFalse(TEXT("First target starts alive"), First->CombatComponent->IsCharacterDead());
		const auto Sense = [&](AActor* Actor, const UAISense& Type, FAIStimulus::FResult Result)
		{
			const FAIStimulus Stimulus(Type, 1.0f, Actor->GetActorLocation(), Observer->GetActorLocation(), Result);
			Perception->RegisterStimulus(Actor, Stimulus);
			Perception->ProcessStimuli();
			// This test world does not dispatch the synthetic callback, so invoke it after updating the snapshot.
			Controller->RefreshVisibleHostiles(Stimulus.Type == UAISense::GetSenseID(UAISense_Sight::StaticClass()) ? Actor : nullptr);
			Controller->OnTargetDetected(Actor, Stimulus);
		};
		Sense(HeardOnly, *GetDefault<UAISense_Hearing>(), FAIStimulus::SensingSucceeded);
		Sense(Friendly, *GetDefault<UAISense_Sight>(), FAIStimulus::SensingSucceeded);
		TestTrue(TEXT("Hearing and friendly sight do not produce hostile visibility"), Controller->VisibleHostileActors.IsEmpty());
		Sense(Friendly, *GetDefault<UAISense_Damage>(), FAIStimulus::SensingSucceeded);
		TestFalse(TEXT("Friendly damage stimulus does not enter combat"), Observer->CombatComponent->IsInCombat());
		Sense(HeardOnly, *GetDefault<UAISense_Damage>(), FAIStimulus::SensingSucceeded);
		TestFalse(TEXT("Hostile damage provides perception without deciding combat entry"), Observer->CombatComponent->IsInCombat());
		TestTrue(TEXT("Damage-only attacker stays outside the Sight candidate list"), Controller->VisibleHostileActors.IsEmpty());
		TestNull(TEXT("Damage-only attacker is not a chase target"), Controller->CurrentEngagementTarget.Get());
		FVector SearchLocation;
		TestFalse(TEXT("Damage without Sight does not create a last-seen clue"), Controller->TryGetFreshLastSeenLocation(SearchLocation));
		TestFalse(TEXT("Perception has not requested combat exit or entry"), Observer->CombatComponent->RequestExitCombat());
		Sense(First, *GetDefault<UAISense_Sight>(), FAIStimulus::SensingSucceeded);
		Sense(Second, *GetDefault<UAISense_Sight>(), FAIStimulus::SensingSucceeded);
		TestEqual(TEXT("Real Sight selection publishes its combat responsibility"),
			Observer->GetWorld()->GetSubsystem<UCombatSignalSubsystem>()->QueryCombatTarget(Observer), static_cast<AActor*>(First));
		TArray<AActor*> SightPerceived;
		Perception->GetCurrentlyPerceivedActors(UAISense_Sight::StaticClass(), SightPerceived);
		TestTrue(TEXT("Perception retains first Sight stimulus"), SightPerceived.Contains(First));
		TestTrue(TEXT("Perception retains second Sight stimulus"), SightPerceived.Contains(Second));
		TestTrue(TEXT("Controller remains possessed after stimulus processing"), Controller->GetPawn() == Observer);
		TestEqual(TEXT("Both hostile characters are visible"), Controller->VisibleHostileActors.Num(), 2);
		if (Controller->VisibleHostileActors.Num() == 2)
		{
			TestEqual(TEXT("Visible hostiles retain discovery order"), Controller->VisibleHostileActors[0].Get(), static_cast<AActor*>(First));
			TestEqual(TEXT("Second hostile remains a candidate"), Controller->VisibleHostileActors[1].Get(), static_cast<AActor*>(Second));
		}
		TestEqual(TEXT("Initial target stays locked as other hostiles appear"), Controller->CurrentEngagementTarget.Get(), static_cast<AActor*>(First));
		Observer->CombatComponent->RequestExitCombat();
		TestNull(TEXT("Explicit exit clears responsibility while perception can retain its actor"),
			Observer->GetWorld()->GetSubsystem<UCombatSignalSubsystem>()->QueryCombatTarget(Observer));
		Observer->CombatComponent->RequestEnterCombat();
		TestEqual(TEXT("Combat entry republishes an unchanged valid AI target"),
			Observer->GetWorld()->GetSubsystem<UCombatSignalSubsystem>()->QueryCombatTarget(Observer), static_cast<AActor*>(First));
		Observer->CombatComponent->RequestExitCombat();
		const FGameplayTag Dead = FGameplayTag::RequestGameplayTag(TEXT("Character.State.Dead"));
		First->AbilitySystemComponent->AddLooseGameplayTag(Dead);
		TestEqual(TEXT("A death tag immediately replaces the selected target without a new perception event"),
			Controller->CurrentEngagementTarget.Get(), static_cast<AActor*>(Second));
		TestFalse(TEXT("The dead visible actor is removed from hostile candidates"), Controller->VisibleHostileActors.Contains(First));
		First->AbilitySystemComponent->RemoveLooseGameplayTag(Dead);
		Sense(First, *GetDefault<UAISense_Sight>(), FAIStimulus::SensingSucceeded);
		Sense(Second, *GetDefault<UAISense_Sight>(), FAIStimulus::SensingFailed);
		Sense(Second, *GetDefault<UAISense_Sight>(), FAIStimulus::SensingSucceeded);
		First->CombatComponent->RequestDeath(FAttributeEventContext());
		TestEqual(TEXT("A death request invalidates the selected target before animation tags"),
			Controller->CurrentEngagementTarget.Get(), static_cast<AActor*>(Second));
		const FGameplayTag Dying = FGameplayTag::RequestGameplayTag(TEXT("Character.State.Dying"));
		Second->AbilitySystemComponent->AddLooseGameplayTag(Dying);
		TestNull(TEXT("The last living target becoming dying clears engagement"), Controller->CurrentEngagementTarget.Get());
		FVector DeathClue;
		TestFalse(TEXT("A dead target creates no investigation destination"), Controller->TryGetFreshLastSeenLocation(DeathClue));
		First->AbilitySystemComponent->AddLooseGameplayTag(Dead);
		First->CombatComponent->FinishDeath();
		TestNull(TEXT("Finishing death does not revive an actor whose death tag remains"), Controller->CurrentEngagementTarget.Get());
		First->AbilitySystemComponent->RemoveLooseGameplayTag(Dead);
		TestEqual(TEXT("Removing death tags can reacquire a still-visible actor without new Sight"),
			Controller->CurrentEngagementTarget.Get(), static_cast<AActor*>(First));
		Second->AbilitySystemComponent->RemoveLooseGameplayTag(Dying);
		TestFalse(TEXT("A visible hostile does not automatically enter combat"), Observer->CombatComponent->IsInCombat());
		TestTrue(TEXT("Behavior can explicitly enter combat after evaluating perception"), Observer->CombatComponent->RequestEnterCombat());
		Sense(First, *GetDefault<UAISense_Sight>(), FAIStimulus::SensingFailed);
		TestEqual(TEXT("Losing sight selects the next discovered hostile"), Controller->CurrentEngagementTarget.Get(), static_cast<AActor*>(Second));
		TestFalse(TEXT("An old target's clue is not offered while another target is visible"), Controller->TryGetFreshLastSeenLocation(SearchLocation));
		// Sight refreshes its stored stimulus while continuously visible without notifying the controller.
		Second->SetActorLocation(FVector(450.0f, 100.0f, 0.0f));
		FAIStimulus ContinuousSight(*GetDefault<UAISense_Sight>(), 1.0f, Second->GetActorLocation(), Observer->GetActorLocation());
		ContinuousSight.SetWantsNotifyOnlyOnValueChange(true);
		Perception->RegisterStimulus(Second, ContinuousSight);
		Perception->ProcessStimuli();
		const FVector SecondSeenLocation = Second->GetActorLocation();
		const FActorPerceptionInfo* SecondInfo = Perception->GetActorInfo(*Second);
		TestEqual(TEXT("Native Sight memory tracks continuous movement without a callback"),
			SecondInfo->GetStimulusLocation(UAISense::GetSenseID(UAISense_Sight::StaticClass())), SecondSeenLocation);
		Second->SetActorLocation(FVector(800.0f, 0.0f, 0.0f));
		Sense(Second, *GetDefault<UAISense_Sight>(), FAIStimulus::SensingFailed);
		TestNull(TEXT("No visible hostile clears engagement"), Controller->CurrentEngagementTarget.Get());
		TestTrue(TEXT("Lost Sight provides the last successful position"), Controller->TryGetFreshLastSeenLocation(SearchLocation));
		TestEqual(TEXT("Failed Sight does not leak the target's new position"), SearchLocation, SecondSeenLocation);

		AddFollow(Observer);
		UStateTree* SearchTree = NewObject<UStateTree>();
		UStateTreeEditorData* SearchEditor = NewObject<UStateTreeEditorData>(SearchTree);
		SearchTree->EditorData = SearchEditor;
		SearchEditor->Schema = NewObject<UStateTreeAIComponentSchema>(SearchEditor);
		UStateTreeState& SearchRoot = SearchEditor->AddSubTree(TEXT("Search"));
		auto& KeepRunning = SearchRoot.AddTask<FStateTreeFindFollowLocationTask>();
		UStateTreeState& Investigate = SearchRoot.AddChildState(TEXT("InvestigateLastSeen"));
		auto& HasClue = Investigate.AddEnterCondition<FStateTreeLastSeenLocationCondition>();
		auto& GetLocation = Investigate.AddTask<FStateTreeGetLastSeenLocationTask>();
		SearchRoot.AddChildState(TEXT("SearchTarget"));
		for (const FStateTreeExternalDataDesc& Desc : SearchEditor->Schema->GetContextDataDescs())
		{
			if (Desc.Name == TEXT("AIController"))
			{
				SearchEditor->AddPropertyBinding(FPropertyBindingPath(Desc.ID), FPropertyBindingPath(KeepRunning.ID, TEXT("AIController")));
				SearchEditor->AddPropertyBinding(FPropertyBindingPath(Desc.ID), FPropertyBindingPath(HasClue.ID, TEXT("AIController")));
				SearchEditor->AddPropertyBinding(FPropertyBindingPath(Desc.ID), FPropertyBindingPath(GetLocation.ID, TEXT("AIController")));
			}
		}
		FStateTreeCompilerLog SearchLog;
		FStateTreeCompiler SearchCompiler(SearchLog);
		if (TestTrue(TEXT("The search selector compiles"), SearchCompiler.Compile(*SearchTree)))
		{
			FStateTreeInstanceData SearchInstance;
			FStateTreeExecutionContext SearchContext(*Controller, *SearchTree, SearchInstance);
			SearchContext.SetContextDataByName(TEXT("AIController"), FStateTreeDataView(Controller));
			SearchContext.SetContextDataByName(TEXT("Actor"), FStateTreeDataView(Observer));
			TestEqual(TEXT("Fresh search starts"), SearchContext.Start(), EStateTreeRunStatus::Running);
			TestTrue(TEXT("A fresh clue selects investigation"), SearchContext.GetActiveStateName().EndsWith(TEXT("InvestigateLastSeen")));
			SearchContext.Stop();
			Controller->LastSeenLocationMaxAge = 0.05f;
			Fixture.World->Tick(LEVELTICK_All, 0.1f);
			TestFalse(TEXT("The last-seen position expires independently of perception MaxAge"), Controller->TryGetFreshLastSeenLocation(SearchLocation));
			TestEqual(TEXT("Expired search starts"), SearchContext.Start(), EStateTreeRunStatus::Running);
			TestTrue(TEXT("An expired clue skips investigation"), SearchContext.GetActiveStateName().EndsWith(TEXT("SearchTarget")));
			SearchContext.Stop();
		}
		Controller->LastSeenLocationMaxAge = 5.0f;
		Second->Destroy();
		TestFalse(TEXT("A destroyed source invalidates its last-seen position"), Controller->TryGetFreshLastSeenLocation(SearchLocation));
		TestTrue(TEXT("Losing sight does not prematurely end combat"), Observer->CombatComponent->IsInCombat());
		Controller->UnPossess();
		TestTrue(TEXT("Unpossess clears visible hostiles"), Controller->VisibleHostileActors.IsEmpty());
		TestFalse(TEXT("Unpossess removes this controller's candidate tag subscriptions"),
			First->AbilitySystemComponent->RegisterGenericGameplayTagEvent().IsBoundToObject(Controller));
		TestFalse(TEXT("Unpossess removes this controller's candidate death subscriptions"),
			First->CombatComponent->OnCombatAvailabilityChanged.IsBoundToObject(Controller));
		TestFalse(TEXT("Unpossess clears the last-seen clue"), Controller->TryGetFreshLastSeenLocation(SearchLocation));
	}
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEngagementSelectionPolicyTest, "IronicRPG.RPGAI.StateTree.EngagementSelectionPolicy",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FEngagementSelectionPolicyTest::RunTest(const FString& Parameters)
{
	FStateTreeAIWorld Fixture(true);
	AEngagementSelectionProbeController* Controller = Fixture.World->SpawnActor<AEngagementSelectionProbeController>(Fixture.SpawnParameters);
	AStateTreeAITestCharacter* Observer = Fixture.World->SpawnActor<AStateTreeAITestCharacter>(Fixture.SpawnParameters);
	AStateTreeAITestCharacter* First = Fixture.World->SpawnActor<AStateTreeAITestCharacter>(Fixture.SpawnParameters);
	AStateTreeAITestCharacter* Second = Fixture.World->SpawnActor<AStateTreeAITestCharacter>(Fixture.SpawnParameters);
	AStateTreeAITestCharacter* Friend = Fixture.World->SpawnActor<AStateTreeAITestCharacter>(Fixture.SpawnParameters);
	AStateTreeAITestCharacter* Unseen = Fixture.World->SpawnActor<AStateTreeAITestCharacter>(Fixture.SpawnParameters);
	Observer->SetTeamTag(FGameplayTag::RequestGameplayTag(TEXT("Team.Ally")));
	Friend->SetTeamTag(FGameplayTag::RequestGameplayTag(TEXT("Team.Ally")));
	for (AStateTreeAITestCharacter* Enemy : { First, Second, Unseen })
	{
		Enemy->SetTeamTag(FGameplayTag::RequestGameplayTag(TEXT("Team.Enemy")));
	}
	Controller->Possess(Observer);
	const auto Sense = [&](AActor* Actor, FAIStimulus::FResult Result)
	{
		const FAIStimulus Stimulus(*GetDefault<UAISense_Sight>(), 1.0f, Actor->GetActorLocation(), Observer->GetActorLocation(), Result);
		Controller->GetPerceptionComponent()->RegisterStimulus(Actor, Stimulus);
		Controller->GetPerceptionComponent()->ProcessStimuli();
		Controller->OnTargetDetected(Actor, Stimulus);
	};
	Sense(First, FAIStimulus::SensingSucceeded);
	Sense(Second, FAIStimulus::SensingSucceeded);
	Sense(Friend, FAIStimulus::SensingSucceeded);
	TestEqual(TEXT("Default selection remains first-discovered and sticky"), Controller->CurrentEngagementTarget.Get(), static_cast<AActor*>(First));
	TestEqual(TEXT("Context provides the controlled observer"), Controller->LastContext.Observer.Get(), static_cast<AActor*>(Observer));
	TestEqual(TEXT("Context contains only living visible hostile candidates"), Controller->LastContext.Candidates.Num(), 2);
	TestEqual(TEXT("Context provides the current eligible selection"), Controller->LastContext.CurrentTarget.Get(), static_cast<AActor*>(First));
	UFunction* Function = ARPGAIController::StaticClass()->FindFunctionByName(TEXT("SelectEngagementTarget"));
	if (TestNotNull(TEXT("Selection is reflected"), Function))
	{
		TestTrue(TEXT("Blueprint can override the native policy"), Function->HasAllFunctionFlags(FUNC_BlueprintEvent | FUNC_Native));
		FStructProperty* Input = FindFProperty<FStructProperty>(Function, TEXT("Context"));
		TestTrue(TEXT("The context is passed as a const reference"), Input && Input->HasAllPropertyFlags(CPF_ConstParm | CPF_ReferenceParm));
	}
	Controller->bOverrideSelection = true;
	Controller->ForcedSelection = Second;
	Controller->RefreshEngagementTarget();
	TestEqual(TEXT("Custom policy can change an otherwise valid target"), Controller->CurrentEngagementTarget.Get(), static_cast<AActor*>(Second));
	Controller->ForcedSelection.Reset();
	Controller->RefreshEngagementTarget();
	TestNull(TEXT("An explicit null decision does not fall back to another enemy"), Controller->CurrentEngagementTarget.Get());
	for (AActor* Invalid : { static_cast<AActor*>(Friend), static_cast<AActor*>(Unseen), static_cast<AActor*>(Observer) })
	{
		Controller->ForcedSelection = Invalid;
		Controller->RefreshEngagementTarget();
		TestNull(TEXT("Friendly, unseen and self results fail closed"), Controller->CurrentEngagementTarget.Get());
	}
	Controller->ForcedSelection = Second;
	Controller->bRefreshDuringSelection = true;
	const int32 Before = Controller->SelectionCalls;
	Controller->RefreshEngagementTarget();
	TestEqual(TEXT("A recursive refresh does not reenter policy evaluation"), Controller->SelectionCalls, Before + 1);
	Controller->bRefreshDuringSelection = false;
	Controller->bKillReturnedTarget = true;
	Controller->RefreshEngagementTarget();
	TestNull(TEXT("A target dying inside the callback is rejected after selection"), Controller->CurrentEngagementTarget.Get());
	TestFalse(TEXT("Post-validation removes the newly dead candidate"), Controller->VisibleHostileActors.Contains(Second));
	Controller->bKillReturnedTarget = false;
	Controller->bOverrideSelection = false;
	Controller->RefreshEngagementTarget();
	TestEqual(TEXT("Returning to the default policy chooses the remaining valid target"),
		Controller->CurrentEngagementTarget.Get(), static_cast<AActor*>(First));
	TestFalse(TEXT("Selection never enters combat"), Observer->CombatComponent->IsInCombat());
	UStateTree* EvaluationTree = NewObject<UStateTree>();
	UStateTreeEditorData* EvaluationEditor = NewObject<UStateTreeEditorData>(EvaluationTree);
	EvaluationTree->EditorData = EvaluationEditor;
	EvaluationEditor->Schema = NewObject<UStateTreeAIComponentSchema>(EvaluationEditor);
	UStateTreeState& EvaluationRoot = EvaluationEditor->AddSubTree(TEXT("Evaluate"));
	EvaluationRoot.AddTransition(EStateTreeTransitionTrigger::OnStateSucceeded, EStateTreeTransitionType::Succeeded);
	EvaluationRoot.AddTransition(EStateTreeTransitionTrigger::OnStateFailed, EStateTreeTransitionType::Failed);
	auto& Evaluation = EvaluationRoot.AddTask<FStateTreeEvaluateEngagementTargetTask>();
	for (const FStateTreeExternalDataDesc& Desc : EvaluationEditor->Schema->GetContextDataDescs())
	{
		if (Desc.Name == TEXT("AIController"))
		{
			EvaluationEditor->AddPropertyBinding(FPropertyBindingPath(Desc.ID), FPropertyBindingPath(Evaluation.ID, TEXT("AIController")));
		}
	}
	FStateTreeCompilerLog EvaluationLog;
	FStateTreeCompiler EvaluationCompiler(EvaluationLog);
	if (TestTrue(TEXT("One-shot engagement evaluation compiles"), EvaluationCompiler.Compile(*EvaluationTree)))
	{
		const auto RunEvaluation = [&]()
		{
			FStateTreeInstanceData Instance;
			FStateTreeExecutionContext Execution(*Controller, *EvaluationTree, Instance);
			Execution.SetContextDataByName(TEXT("AIController"), FStateTreeDataView(Controller));
			Execution.SetContextDataByName(TEXT("Actor"), FStateTreeDataView(Observer));
			EStateTreeRunStatus Result = Execution.Start();
			if (Result == EStateTreeRunStatus::Running) { Result = Execution.Tick(0.01f); }
			Execution.Stop();
			return Result;
		};
		Controller->bOverrideSelection = true;
		Controller->ForcedSelection = First;
		int32 Calls = Controller->SelectionCalls;
		TestEqual(TEXT("Evaluation succeeds with a committed policy target"), RunEvaluation(), EStateTreeRunStatus::Succeeded);
		TestEqual(TEXT("The task evaluates policy exactly once"), Controller->SelectionCalls, Calls + 1);
		Controller->ForcedSelection.Reset();
		TestEqual(TEXT("A null policy result fails immediately without fallback"), RunEvaluation(), EStateTreeRunStatus::Failed);
		TestNull(TEXT("Failed evaluation clears the former target"), Controller->CurrentEngagementTarget.Get());
		Controller->ForcedSelection = Unseen;
		TestEqual(TEXT("A policy result outside both candidate sets fails"), RunEvaluation(), EStateTreeRunStatus::Failed);
	}
	Controller->UnPossess();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStateTreeAIEngagementTargetBinding, "IronicRPG.RPGAI.StateTree.EngagementTargetBinding",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStateTreeAIEngagementTargetBinding::RunTest(const FString& Parameters)
{
	UStateTree* Tree = NewObject<UStateTree>();
	UStateTreeEditorData* Editor = NewObject<UStateTreeEditorData>(Tree);
	Tree->EditorData = Editor;
	Editor->Schema = NewObject<UStateTreeAIComponentSchema>(Editor);
	UStateTreeState& Root = Editor->AddSubTree(TEXT("Root"));
	auto& Source = Root.AddTask<FStateTreeGetEngagementTargetTask>();
	auto& Move = Root.AddTask<FStateTreeMoveToTask>();
	for (const FStateTreeExternalDataDesc& Desc : Editor->Schema->GetContextDataDescs())
	{
		if (Desc.Name == TEXT("AIController"))
		{
			Editor->AddPropertyBinding(FPropertyBindingPath(Desc.ID), FPropertyBindingPath(Source.ID, TEXT("AIController")));
			Editor->AddPropertyBinding(FPropertyBindingPath(Desc.ID), FPropertyBindingPath(Move.ID, TEXT("AIController")));
		}
	}
	Editor->AddPropertyBinding(FPropertyBindingPath(Source.ID, TEXT("TargetActor")), FPropertyBindingPath(Move.ID, TEXT("TargetActor")));
	FStateTreeCompilerLog Log;
	FStateTreeCompiler Compiler(Log);
	return TestTrue(TEXT("The engagement target output binds to the built-in Move To actor input"), Compiler.Compile(*Tree));
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStateTreeAILastSeenLocationBinding, "IronicRPG.RPGAI.StateTree.LastSeenLocationBinding",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStateTreeAILastSeenLocationBinding::RunTest(const FString& Parameters)
{
	UStateTree* Tree = NewObject<UStateTree>();
	UStateTreeEditorData* Editor = NewObject<UStateTreeEditorData>(Tree);
	Tree->EditorData = Editor;
	Editor->Schema = NewObject<UStateTreeAIComponentSchema>(Editor);
	UStateTreeState& Root = Editor->AddSubTree(TEXT("Search"));
	UStateTreeState& Investigate = Root.AddChildState(TEXT("InvestigateLastSeen"));
	auto& Condition = Investigate.AddEnterCondition<FStateTreeLastSeenLocationCondition>();
	auto& Source = Investigate.AddTask<FStateTreeGetLastSeenLocationTask>();
	auto& Move = Investigate.AddTask<FStateTreeMoveToTask>();
	Root.AddChildState(TEXT("SearchTarget"));
	for (const FStateTreeExternalDataDesc& Desc : Editor->Schema->GetContextDataDescs())
	{
		if (Desc.Name == TEXT("AIController"))
		{
			Editor->AddPropertyBinding(FPropertyBindingPath(Desc.ID), FPropertyBindingPath(Condition.ID, TEXT("AIController")));
			Editor->AddPropertyBinding(FPropertyBindingPath(Desc.ID), FPropertyBindingPath(Source.ID, TEXT("AIController")));
			Editor->AddPropertyBinding(FPropertyBindingPath(Desc.ID), FPropertyBindingPath(Move.ID, TEXT("AIController")));
		}
	}
	Editor->AddPropertyBinding(FPropertyBindingPath(Source.ID, TEXT("Destination")), FPropertyBindingPath(Move.ID, TEXT("Destination")));
	FStateTreeCompilerLog Log;
	FStateTreeCompiler Compiler(Log);
	return TestTrue(TEXT("The last-seen condition and destination output compile with Move To"), Compiler.Compile(*Tree));
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStateTreeAIInitialSight, "IronicRPG.RPGAI.StateTree.InitialSight",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStateTreeAIInitialSight::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UGameInstance> GameInstance(NewObject<UGameInstance>(GEngine));
	GameInstance->InitializeStandalone(TEXT("StateTreeInitialSight"));
	UWorld* World = GameInstance->GetWorld();
	World->CreateAISystem();
	World->SetGameMode(FURL());
	FActorSpawnParameters SpawnParameters;
	SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AStateTreeAITestCharacter* Player = World->SpawnActor<AStateTreeAITestCharacter>(SpawnParameters);
	Player->TestDefaultTeamTag = FGameplayTag::RequestGameplayTag(TEXT("Team.Ally"));
	Player->SetActorLocation(FVector(300.0f, 0.0f, 0.0f));
	ARPGAIController* Controller = World->SpawnActor<ARPGAIController>(SpawnParameters);
	AStateTreeAITestCharacter* Enemy = World->SpawnActor<AStateTreeAITestCharacter>(SpawnParameters);
	Enemy->TestDefaultTeamTag = FGameplayTag::RequestGameplayTag(TEXT("Team.Enemy"));
	World->InitializeActorsForPlay(FURL());
	World->BeginPlay();
	Controller->Possess(Enemy);
	for (int32 Index = 0; Index < 20 && Controller->CurrentEngagementTarget != Player; ++Index)
	{
		World->Tick(LEVELTICK_All, 0.1f);
	}
	const bool bDetected = TestEqual(TEXT("A hostile already in front of the enemy is acquired at startup"),
		Controller->CurrentEngagementTarget.Get(), static_cast<AActor*>(Player));
	UStateTree* Tree = MakeFollowTree(*this, false, true);
	if (!bDetected || !Tree)
	{
		GameInstance->Shutdown();
		return false;
	}
	AddFollow(Enemy);
	UCharacterAsset* Asset = NewObject<UCharacterAsset>();
	FindFProperty<FSoftObjectProperty>(UCharacterAsset::StaticClass(), TEXT("StateTree"))->SetObjectPropertyValue_InContainer(Asset, Tree);
	Enemy->SetTestAsset(Asset);
	Enemy->SetCharacterData(FCharacterSaveData());
	Enemy->CompleteInitialization();
	TestEqual(TEXT("The late-started StateTree is active"), Controller->StateTreeComponent->GetStateTreeRunStatus(), EStateTreeRunStatus::Running);
	Controller->StateTreeComponent->TickComponent(0.1f, LEVELTICK_All, nullptr);
	const bool bEventDelivered = TestEqual(TEXT("Initial sight reaches a StateTree that starts after perception"),
		Controller->StateTreeComponent->GetStateTreeRunStatus(), EStateTreeRunStatus::Succeeded);
	Controller->UnPossess();
	GameInstance->Shutdown();
	return bEventDelivered;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStateTreeAISightLocationTracking, "IronicRPG.RPGAI.StateTree.SightLocationTracking",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStateTreeAISightLocationTracking::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UGameInstance> GameInstance(NewObject<UGameInstance>(GEngine));
	GameInstance->InitializeStandalone(TEXT("StateTreeSightLocationTracking"));
	UWorld* World = GameInstance->GetWorld();
	World->CreateAISystem();
	World->SetGameMode(FURL());
	FActorSpawnParameters SpawnParameters;
	SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AStateTreeAITestCharacter* Player = World->SpawnActor<AStateTreeAITestCharacter>(SpawnParameters);
	Player->TestDefaultTeamTag = FGameplayTag::RequestGameplayTag(TEXT("Team.Ally"));
	Player->GetCharacterMovement()->DisableMovement();
	Player->SetActorLocation(FVector(300.0f, 0.0f, 0.0f));
	ARPGAIController* Controller = World->SpawnActor<ARPGAIController>(SpawnParameters);
	AStateTreeAITestCharacter* Enemy = World->SpawnActor<AStateTreeAITestCharacter>(SpawnParameters);
	Enemy->TestDefaultTeamTag = FGameplayTag::RequestGameplayTag(TEXT("Team.Enemy"));
	Enemy->GetCharacterMovement()->DisableMovement();
	World->InitializeActorsForPlay(FURL());
	World->BeginPlay();
	Player->GetCharacterMovement()->DisableMovement();
	Enemy->GetCharacterMovement()->DisableMovement();
	Player->SetActorLocation(FVector(300.0f, 0.0f, 0.0f));
	Controller->Possess(Enemy);
	for (int32 Index = 0; Index < 20 && Controller->CurrentEngagementTarget != Player; ++Index)
	{
		World->Tick(LEVELTICK_All, 0.1f);
	}
	TestEqual(TEXT("Real sight acquires the initial target"), Controller->CurrentEngagementTarget.Get(), static_cast<AActor*>(Player));
	const FVector LatestVisibleLocation(600.0f, 0.0f, 0.0f);
	Player->SetActorLocation(LatestVisibleLocation);
	for (int32 Index = 0; Index < 20; ++Index)
	{
		World->Tick(LEVELTICK_All, 0.1f);
	}
	const FActorPerceptionInfo* Info = Controller->GetPerceptionComponent()->GetActorInfo(*Player);
	if (TestNotNull(TEXT("Real sight retains perception info"), Info))
	{
		TestEqual(TEXT("Continuous real sight updates location inside the former auto-success range"),
			Info->GetStimulusLocation(UAISense::GetSenseID(UAISense_Sight::StaticClass())), LatestVisibleLocation);
	}
	// Behind the observer, still within 900 units of the original sight point.
	Player->SetActorLocation(FVector(-300.0f, 0.0f, 0.0f));
	for (int32 Index = 0; Index < 20 && Controller->CurrentEngagementTarget; ++Index)
	{
		World->Tick(LEVELTICK_All, 0.1f);
	}
	TestNull(TEXT("Leaving the sight cone loses the target without auto-success"), Controller->CurrentEngagementTarget.Get());
	FVector Snapshot;
	TestTrue(TEXT("Loss of real sight creates a search snapshot"), Controller->TryGetFreshLastSeenLocation(Snapshot));
	TestEqual(TEXT("The search snapshot is the latest visible location, not the hidden actor location"), Snapshot, LatestVisibleLocation);
	// Report the production Blueprint default too: saved overrides can differ from native defaults.
	if (UClass* BlueprintClass = LoadClass<ARPGAIController>(nullptr, TEXT("/Game/BP_RPGAIController.BP_RPGAIController_C")))
	{
		ARPGAIController* Defaults = BlueprintClass->GetDefaultObject<ARPGAIController>();
		const UAISenseConfig_Sight* Config = Cast<UAISenseConfig_Sight>(
			Defaults->GetPerceptionComponent()->GetSenseConfig(UAISense::GetSenseID(UAISense_Sight::StaticClass())));
		if (Config)
		{
			AddInfo(FString::Printf(TEXT("BP_RPGAIController AutoSuccessRangeFromLastSeenLocation = %g (disabled = %g)"),
				Config->AutoSuccessRangeFromLastSeenLocation, FAISystem::InvalidRange));
		}
	}
	Controller->UnPossess();
	GameInstance->Shutdown();
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStateTreeAIDamageSense, "IronicRPG.RPGAI.StateTree.DamageSense",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStateTreeAIDamageSense::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UGameInstance> GameInstance(NewObject<UGameInstance>(GEngine));
	GameInstance->InitializeStandalone(TEXT("StateTreeDamageSense"));
	UWorld* World = GameInstance->GetWorld();
	World->CreateAISystem();
	World->SetGameMode(FURL());
	FActorSpawnParameters SpawnParameters;
	SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AStateTreeAITestCharacter* Attacker = World->SpawnActor<AStateTreeAITestCharacter>(SpawnParameters);
	Attacker->TestDefaultTeamTag = FGameplayTag::RequestGameplayTag(TEXT("Team.Ally"));
	Attacker->SetActorLocation(FVector(3000.0f, 0.0f, 0.0f));
	ARPGAIController* Controller = World->SpawnActor<ARPGAIController>(SpawnParameters);
	AStateTreeAITestCharacter* Observer = World->SpawnActor<AStateTreeAITestCharacter>(SpawnParameters);
	Observer->TestDefaultTeamTag = FGameplayTag::RequestGameplayTag(TEXT("Team.Enemy"));
	World->InitializeActorsForPlay(FURL());
	World->BeginPlay();
	Controller->Possess(Observer);
	TestNotNull(TEXT("Damage sense is configured"), Controller->GetPerceptionComponent()->GetSenseConfig(UAISense::GetSenseID(UAISense_Damage::StaticClass())));
	FAttributeEventContext Damage;
	Damage.SourceActor = Attacker;
	Damage.TargetActor = Observer;
	Damage.OldValue = 100.0f;
	Damage.NewValue = 70.0f;
	Damage.Delta = -30.0f;
	Observer->CombatComponent->HandleDamage(Damage);
	for (int32 Index = 0; Index < 20; ++Index)
	{
		World->Tick(LEVELTICK_All, 0.1f);
	}
	TArray<AActor*> DamagePerceived;
	Controller->GetPerceptionComponent()->GetCurrentlyPerceivedActors(UAISense_Damage::StaticClass(), DamagePerceived);
	TestTrue(TEXT("GAS damage is reported to the damaged AI's Damage sense"), DamagePerceived.Contains(Attacker));
	TestFalse(TEXT("Real hostile Damage stimulus does not decide combat entry"), Observer->CombatComponent->IsInCombat());
	TestTrue(TEXT("Damage from beyond sight does not create a visible target"), Controller->VisibleHostileActors.IsEmpty());
	TestNull(TEXT("Damage from beyond sight does not create a chase target"), Controller->CurrentEngagementTarget.Get());
	Controller->GetPerceptionComponent()->ForgetActor(Attacker);
	Damage.Delta = 0.0f;
	Observer->CombatComponent->HandleDamage(Damage);
	World->Tick(LEVELTICK_All, 0.1f);
	DamagePerceived.Reset();
	Controller->GetPerceptionComponent()->GetCurrentlyPerceivedActors(UAISense_Damage::StaticClass(), DamagePerceived);
	TestFalse(TEXT("Zero effective damage produces no new Damage stimulus"), DamagePerceived.Contains(Attacker));
	Controller->UnPossess();
	GameInstance->Shutdown();
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStateTreeAIDestroyedTarget, "IronicRPG.RPGAI.StateTree.DestroyedTarget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStateTreeAIDestroyedTarget::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UGameInstance> GameInstance(NewObject<UGameInstance>(GEngine));
	GameInstance->InitializeStandalone(TEXT("StateTreeDestroyedTarget"));
	UWorld* World = GameInstance->GetWorld();
	World->CreateAISystem();
	World->SetGameMode(FURL());
	FActorSpawnParameters SpawnParameters;
	SpawnParameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	AStateTreeAITestCharacter* First = World->SpawnActor<AStateTreeAITestCharacter>(SpawnParameters);
	AStateTreeAITestCharacter* Second = World->SpawnActor<AStateTreeAITestCharacter>(SpawnParameters);
	First->TestDefaultTeamTag = FGameplayTag::RequestGameplayTag(TEXT("Team.Ally"));
	Second->TestDefaultTeamTag = FGameplayTag::RequestGameplayTag(TEXT("Team.Ally"));
	First->SetActorLocation(FVector(300.0f, -100.0f, 0.0f));
	Second->SetActorLocation(FVector(300.0f, 100.0f, 0.0f));
	ARPGAIController* Controller = World->SpawnActor<ARPGAIController>(SpawnParameters);
	AStateTreeAITestCharacter* Enemy = World->SpawnActor<AStateTreeAITestCharacter>(SpawnParameters);
	Enemy->TestDefaultTeamTag = FGameplayTag::RequestGameplayTag(TEXT("Team.Enemy"));
	World->InitializeActorsForPlay(FURL());
	World->BeginPlay();
	Controller->Possess(Enemy);
	for (int32 Index = 0; Index < 20 && Controller->VisibleHostileActors.Num() < 2; ++Index)
	{
		World->Tick(LEVELTICK_All, 0.1f);
	}
	const bool bBothVisible = TestEqual(TEXT("Both hostile actors are visible before destruction"), Controller->VisibleHostileActors.Num(), 2);
	if (bBothVisible)
	{
		AActor* Selected = Controller->CurrentEngagementTarget.Get();
		AActor* Remaining = Selected == First ? static_cast<AActor*>(Second) : static_cast<AActor*>(First);
		TestNotNull(TEXT("One hostile is selected"), Selected);
		Selected->Destroy();
		TestEqual(TEXT("Destruction immediately selects the already visible alternative"), Controller->CurrentEngagementTarget.Get(), Remaining);
		TestFalse(TEXT("Destroyed target leaves the visible candidate list immediately"), Controller->VisibleHostileActors.Contains(Selected));
		Remaining->Destroy();
		TestNull(TEXT("Destruction of the last hostile clears engagement immediately"), Controller->CurrentEngagementTarget.Get());
	}
	Controller->UnPossess();
	GameInstance->Shutdown();
	return bBothVisible;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStateTreeAIStoryModeEvent, "IronicRPG.RPGAI.StateTree.StoryModeChangedEvent",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStateTreeAIStoryModeEvent::RunTest(const FString&)
{
	FStateTreeAIWorld Fixture;
	UStateTree* EnterTree = MakeFollowTree(*this, false, false, false, 0.1f, true);
	UStateTree* ExitTree = MakeFollowTree(*this, false, false, false, 0.1f, false);
	if (!EnterTree || !ExitTree) { return false; }
	auto* Controller = Fixture.World->SpawnActor<ARPGAIController>(Fixture.SpawnParameters);
	auto* Pawn = Fixture.World->SpawnActor<AStateTreeAITestCharacter>(Fixture.SpawnParameters);
	AddFollow(Pawn);
	auto* Asset = NewObject<UCharacterAsset>();
	auto* TreeProperty = FindFProperty<FSoftObjectProperty>(UCharacterAsset::StaticClass(), TEXT("StateTree"));
	TreeProperty->SetObjectPropertyValue_InContainer(Asset, EnterTree);
	Pawn->SetTestAsset(Asset);
	Pawn->SetCharacterData(FCharacterSaveData());
	Controller->DispatchBeginPlay();
	Controller->Possess(Pawn);
	Pawn->CompleteInitialization();
	TestEqual(TEXT("Autonomous StateTree starts running"), Controller->StateTreeComponent->GetStateTreeRunStatus(), EStateTreeRunStatus::Running);
	const FGuid Request = FGuid::NewGuid();
	TestTrue(TEXT("AI accepts a story request"), Controller->SetStoryModeRequest(Request, true));
	Controller->StateTreeComponent->TickComponent(0.1f, LEVELTICK_All, nullptr);
	TestEqual(TEXT("The native event and enter condition select the story route"),
		Controller->StateTreeComponent->GetStateTreeRunStatus(), EStateTreeRunStatus::Succeeded);
	TreeProperty->SetObjectPropertyValue_InContainer(Asset, ExitTree);
	TestTrue(TEXT("StateTree restarts with the story-exit rule"), Controller->StartCharacterStateTree());
	TestTrue(TEXT("AI releases the request"), Controller->SetStoryModeRequest(Request, false));
	Controller->StateTreeComponent->TickComponent(0.1f, LEVELTICK_All, nullptr);
	TestEqual(TEXT("The native event and exit condition select the return route"),
		Controller->StateTreeComponent->GetStateTreeRunStatus(), EStateTreeRunStatus::Succeeded);
	Controller->UnPossess();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStateTreeAIStoryModeSightResume, "IronicRPG.RPGAI.StateTree.StoryModeSightResume",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStateTreeAIStoryModeSightResume::RunTest(const FString&)
{
	const auto Fixture = MakeShared<FStateTreeAIWorld>(true);
	auto* Tree = MakeFollowTree(*this, false, true, false, 0.1f, {}, true);
	if (!Tree) { return false; }
	auto* Controller = Fixture->World->SpawnActor<ARPGAIController>(Fixture->SpawnParameters);
	auto* Pawn = Fixture->World->SpawnActor<AStateTreeAITestCharacter>(Fixture->SpawnParameters);
	auto* Player = Fixture->World->SpawnActor<AStateTreeAITestCharacter>(Fixture->SpawnParameters);
	Pawn->TestDefaultTeamTag = FGameplayTag::RequestGameplayTag(TEXT("Team.Enemy"));
	Player->TestDefaultTeamTag = FGameplayTag::RequestGameplayTag(TEXT("Team.Ally"));
	Player->SetActorLocation(FVector(300.0, 0.0, 0.0));
	AddFollow(Pawn);
	auto* Asset = NewObject<UCharacterAsset>();
	FindFProperty<FSoftObjectProperty>(UCharacterAsset::StaticClass(), TEXT("StateTree"))->SetObjectPropertyValue_InContainer(Asset, Tree);
	Pawn->SetTestAsset(Asset);
	Pawn->SetCharacterData(FCharacterSaveData());
	Controller->DispatchBeginPlay();
	Controller->Possess(Pawn);
	Pawn->CompleteInitialization();
	const FGuid First = FGuid::NewGuid();
	const FGuid Second = FGuid::NewGuid();
	Pawn->SetTeamTag(FGameplayTag::RequestGameplayTag(TEXT("Team.Enemy")));
	Player->SetTeamTag(FGameplayTag::RequestGameplayTag(TEXT("Team.Ally")));
	Controller->SetStoryModeRequest(First, true);
	Controller->SetStoryModeRequest(Second, true);
	auto* Perception = Controller->GetPerceptionComponent();
	Perception->RegisterStimulus(Player, FAIStimulus(*GetDefault<UAISense_Sight>(), 1.0f,
		Player->GetActorLocation(), Pawn->GetActorLocation(), FAIStimulus::SensingSucceeded));
	Perception->ProcessStimuli();
	Controller->RefreshEngagementTarget();
	TestEqual(TEXT("Player is already visible during the story"), Controller->CurrentEngagementTarget.Get(), static_cast<AActor*>(Player));
	Controller->StateTreeComponent->TickComponent(0.1f, LEVELTICK_All, nullptr);
	TestTrue(TEXT("Restart clears the already consumed sight event"), Controller->StartCharacterStateTree());
	Controller->SetStoryModeRequest(First, false);
	Controller->StateTreeComponent->TickComponent(0.1f, LEVELTICK_All, nullptr);
	TestEqual(TEXT("Another story owner prevents autonomous perception resume"),
		Controller->StateTreeComponent->GetStateTreeRunStatus(), EStateTreeRunStatus::Running);
	Controller->SetStoryModeRequest(Second, false);
	Controller->StateTreeComponent->TickComponent(0.1f, LEVELTICK_All, nullptr);
	TestEqual(TEXT("Story exit reaches the autonomous branch before perception resumes"),
		Controller->StateTreeComponent->GetStateTreeRunStatus(), EStateTreeRunStatus::Running);
	Fixture->World->GetTimerManager().Tick(0.1f);
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, Fixture, Controller, Player, ReleaseFrame = GFrameCounter]()
	{
		if (GFrameCounter == ReleaseFrame) { return false; }
		Fixture->World->GetTimerManager().Tick(0.1f);
		Controller->StateTreeComponent->TickComponent(0.1f, LEVELTICK_All, nullptr);
		TestEqual(TEXT("Final story release wakes perception transitions even when sight has not changed"),
			Controller->StateTreeComponent->GetStateTreeRunStatus(), EStateTreeRunStatus::Succeeded);
		TestEqual(TEXT("The already visible player remains the engagement target"), Controller->CurrentEngagementTarget.Get(), static_cast<AActor*>(Player));
		Controller->UnPossess();
		return true;
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStateTreeAIStoryModeResumeCancellation, "IronicRPG.RPGAI.StateTree.StoryModeResumeCancellation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStateTreeAIStoryModeResumeCancellation::RunTest(const FString&)
{
	const auto Fixture = MakeShared<FStateTreeAIWorld>(true);
	auto* Controller = Fixture->World->SpawnActor<AEngagementSelectionProbeController>(Fixture->SpawnParameters);
	auto* Pawn = Fixture->World->SpawnActor<AStateTreeAITestCharacter>(Fixture->SpawnParameters);
	auto* Replacement = Fixture->World->SpawnActor<AStateTreeAITestCharacter>(Fixture->SpawnParameters);
	Controller->Possess(Pawn);
	const FGuid Request = FGuid::NewGuid();
	Controller->SetStoryModeRequest(Request, true);
	Controller->SetStoryModeRequest(Request, false);
	Controller->SetStoryModeRequest(Request, true);
	const int32 SelectionCalls = Controller->SelectionCalls;
	Fixture->World->GetTimerManager().Tick(0.1f);
	ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand(
		[this, Fixture, Controller, Replacement, Request, SelectionCalls, Frame = GFrameCounter, Phase = 0, ReplacementCalls = 0]() mutable
	{
		if (GFrameCounter == Frame) { return false; }
		Fixture->World->GetTimerManager().Tick(0.1f);
		if (Phase == 0)
		{
			TestEqual(TEXT("Reentering story mode cancels the queued perception rebuild"), Controller->SelectionCalls, SelectionCalls);
			Controller->SetStoryModeRequest(Request, false);
			Controller->UnPossess();
			Controller->Possess(Replacement);
			ReplacementCalls = Controller->SelectionCalls;
			Frame = GFrameCounter;
			++Phase;
			return false;
		}
		TestEqual(TEXT("An old pawn's pending resume never refreshes its replacement"), Controller->SelectionCalls, ReplacementCalls);
		TestFalse(TEXT("Replacement has no inherited story request"), Controller->IsStoryModeRequested());
		Controller->UnPossess();
		return true;
	}));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStateTreeAICombatChangedEvent, "IronicRPG.RPGAI.StateTree.CombatChangedEvent",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStateTreeAICombatChangedEvent::RunTest(const FString& Parameters)
{
	FStateTreeAIWorld Fixture;
	UStateTree* Tree = MakeFollowTree(*this, false, false, true);
	if (!Tree) { return false; }
	ARPGAIController* Controller = Fixture.World->SpawnActor<ARPGAIController>(Fixture.SpawnParameters);
	AStateTreeAITestCharacter* Pawn = Fixture.World->SpawnActor<AStateTreeAITestCharacter>(Fixture.SpawnParameters);
	AddFollow(Pawn);
	UCharacterAsset* Asset = NewObject<UCharacterAsset>();
	FindFProperty<FSoftObjectProperty>(UCharacterAsset::StaticClass(), TEXT("StateTree"))->SetObjectPropertyValue_InContainer(Asset, Tree);
	Pawn->SetTestAsset(Asset);
	Pawn->SetCharacterData(FCharacterSaveData());
	Controller->DispatchBeginPlay();
	Controller->Possess(Pawn);
	Pawn->CompleteInitialization();
	TestEqual(TEXT("Combat event test starts active"), Controller->StateTreeComponent->GetStateTreeRunStatus(), EStateTreeRunStatus::Running);
	TestTrue(TEXT("AI controller is bound to combat changes"), Pawn->CombatComponent->OnCombatStateChanged.IsBound());
	TestTrue(TEXT("Entry changes combat state"), Pawn->CombatComponent->RequestEnterCombat());
	Controller->StateTreeComponent->TickComponent(0.1f, LEVELTICK_All, nullptr);
	TestEqual(TEXT("Entering combat wakes the active StateTree"), Controller->StateTreeComponent->GetStateTreeRunStatus(), EStateTreeRunStatus::Succeeded);
	TestTrue(TEXT("StateTree restarts to test combat exit"), Controller->StartCharacterStateTree());
	TestTrue(TEXT("Exit changes combat state"), Pawn->CombatComponent->RequestExitCombat());
	Controller->StateTreeComponent->TickComponent(0.1f, LEVELTICK_All, nullptr);
	TestEqual(TEXT("Leaving combat wakes the active StateTree"), Controller->StateTreeComponent->GetStateTreeRunStatus(), EStateTreeRunStatus::Succeeded);
	Controller->UnPossess();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStateTreeAICombatState, "IronicRPG.RPGAI.StateTree.CombatState",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStateTreeAICombatState::RunTest(const FString& Parameters)
{
	FStateTreeAIWorld Fixture;
	AAIController* Controller = Fixture.World->SpawnActor<AAIController>(Fixture.SpawnParameters);
	AStateTreeAITestCharacter* Pawn = Fixture.World->SpawnActor<AStateTreeAITestCharacter>(Fixture.SpawnParameters);
	AddFollow(Pawn);
	Controller->Possess(Pawn);
	UCombatComponent* Combat = Pawn->CombatComponent;
	TestFalse(TEXT("Characters start outside combat"), Combat->IsInCombat());

	const auto CheckCondition = [this, Controller, Pawn](bool bExpectedInCombat, bool bShouldEnter)
	{
		UStateTree* Tree = NewObject<UStateTree>();
		UStateTreeEditorData* Editor = NewObject<UStateTreeEditorData>(Tree);
		Tree->EditorData = Editor;
		Editor->Schema = NewObject<UStateTreeAIComponentSchema>(Editor);
		UStateTreeState& Root = Editor->AddSubTree(TEXT("Root"));
		auto& Find = Root.AddTask<FStateTreeFindFollowLocationTask>();
		UStateTreeState& Matching = Root.AddChildState(TEXT("Matching"));
		auto& Condition = Matching.AddEnterCondition<FStateTreeCombatStateCondition>();
		Condition.GetNode().bExpectedInCombat = bExpectedInCombat;
		Root.AddChildState(TEXT("Fallback"));
		Root.AddTransition(EStateTreeTransitionTrigger::OnStateFailed, EStateTreeTransitionType::Failed);
		for (const FStateTreeExternalDataDesc& Desc : Editor->Schema->GetContextDataDescs())
		{
			if (Desc.Name == TEXT("AIController"))
			{
				Editor->AddPropertyBinding(FPropertyBindingPath(Desc.ID), FPropertyBindingPath(Find.ID, TEXT("AIController")));
			}
			else if (Desc.Name == TEXT("Actor"))
			{
				Editor->AddPropertyBinding(FPropertyBindingPath(Desc.ID), FPropertyBindingPath(Condition.ID, TEXT("Actor")));
			}
		}
		FStateTreeCompilerLog Log;
		FStateTreeCompiler Compiler(Log);
		if (!TestTrue(TEXT("Combat condition compiles in the AI schema"), Compiler.Compile(*Tree)))
		{
			return;
		}
		FStateTreeInstanceData Instance;
		FStateTreeExecutionContext Context(*Controller, *Tree, Instance);
		Context.SetContextDataByName(TEXT("AIController"), FStateTreeDataView(Controller));
		Context.SetContextDataByName(TEXT("Actor"), FStateTreeDataView(Pawn));
		TestEqual(TEXT("The combat test tree starts"), Context.Start(), EStateTreeRunStatus::Running);
		TestTrue(TEXT("Combat condition selects the matching or fallback state"),
			Context.GetActiveStateName().EndsWith(bShouldEnter ? TEXT("Matching") : TEXT("Fallback")));
		Context.Stop();
	};

	CheckCondition(true, false);
	CheckCondition(false, true);
	TestTrue(TEXT("Enter combat changes state once"), Combat->RequestEnterCombat());
	TestFalse(TEXT("Repeated entry is idempotent"), Combat->RequestEnterCombat());
	CheckCondition(true, true);
	CheckCondition(false, false);
	TestTrue(TEXT("Explicit exit succeeds"), Combat->RequestExitCombat());
	TestFalse(TEXT("Repeated exit is idempotent"), Combat->RequestExitCombat());
	CheckCondition(false, true);

	FStructProperty* DeadTagProperty = FindFProperty<FStructProperty>(UCombatComponent::StaticClass(), TEXT("DeadTag"));
	if (TestNotNull(TEXT("The death tag is configurable"), DeadTagProperty))
	{
		*DeadTagProperty->ContainerPtrToValuePtr<FGameplayTag>(Combat) =
			FGameplayTag::RequestGameplayTag(TEXT("Character.State.Dead"));
		Pawn->AbilitySystemComponent->AddLooseGameplayTag(FGameplayTag::RequestGameplayTag(TEXT("Character.State.Dead")));
		TestFalse(TEXT("Dead characters cannot enter combat"), Combat->RequestEnterCombat());
		Pawn->AbilitySystemComponent->RemoveLooseGameplayTag(FGameplayTag::RequestGameplayTag(TEXT("Character.State.Dead")));
	}
	Controller->UnPossess();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStateTreeAICombatTasks, "IronicRPG.RPGAI.StateTree.CombatStateTasks",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStateTreeAICombatTasks::RunTest(const FString& Parameters)
{
	FStateTreeAIWorld Fixture;
	AAIController* Controller = Fixture.World->SpawnActor<AAIController>(Fixture.SpawnParameters);
	AStateTreeAITestCharacter* Pawn = Fixture.World->SpawnActor<AStateTreeAITestCharacter>(Fixture.SpawnParameters);
	Controller->Possess(Pawn);
	int32 Notifications = 0;
	const FDelegateHandle Subscription = Pawn->CombatComponent->OnCombatStateChanged.AddLambda([&Notifications](bool) { ++Notifications; });
	const auto RunRequest = [this, Controller, Pawn](bool bEnter, AActor* Subject)
	{
		UStateTree* Tree = NewObject<UStateTree>();
		UStateTreeEditorData* Editor = NewObject<UStateTreeEditorData>(Tree);
		Tree->EditorData = Editor;
		Editor->Schema = NewObject<UStateTreeAIComponentSchema>(Editor);
		UStateTreeState& Root = Editor->AddSubTree(TEXT("Request"));
		const FGuid TaskID = bEnter ? Root.AddTask<FStateTreeEnterCombatTask>().ID : Root.AddTask<FStateTreeExitCombatTask>().ID;
		FStructProperty* ParamsProperty = FindFProperty<FStructProperty>(UStateTreeEditorData::StaticClass(), TEXT("RootParameterPropertyBag"));
		ParamsProperty->ContainerPtrToValuePtr<FInstancedPropertyBag>(Editor)->AddProperty(TEXT("Subject"), EPropertyBagPropertyType::Object,
			AActor::StaticClass());
		Editor->AddPropertyBinding(FPropertyBindingPath(Editor->GetRootParametersGuid(), TEXT("Subject")), FPropertyBindingPath(TaskID, TEXT("Actor")));
		Root.AddTransition(EStateTreeTransitionTrigger::OnStateSucceeded, EStateTreeTransitionType::Succeeded);
		Root.AddTransition(EStateTreeTransitionTrigger::OnStateFailed, EStateTreeTransitionType::Failed);
		FStateTreeCompilerLog Log;
		FStateTreeCompiler Compiler(Log);
		if (!TestTrue(TEXT("Shared combat request task compiles"), Compiler.Compile(*Tree)))
		{
			Log.DumpToLog(LogTemp);
			return EStateTreeRunStatus::Failed;
		}
		FStateTreeInstanceData Instance;
		FStateTreeExecutionContext Context(*Controller, *Tree, Instance);
		Context.SetContextDataByName(TEXT("AIController"), FStateTreeDataView(Controller));
		Context.SetContextDataByName(TEXT("Actor"), FStateTreeDataView(Pawn));
		FInstancedPropertyBag Params(Tree->GetDefaultParameters());
		Params.SetValueObject(TEXT("Subject"), Subject);
		const EStateTreeRunStatus Start = Context.Start(Params.GetValue());
		const EStateTreeRunStatus Result = Start == EStateTreeRunStatus::Running ? Context.Tick(0.0f) : Start;
		Context.Stop();
		return Result;
	};
	TestEqual(TEXT("Entry succeeds"), RunRequest(true, Pawn), EStateTreeRunStatus::Succeeded);
	TestTrue(TEXT("Component owns the entered state"), Pawn->CombatComponent->IsInCombat());
	TestEqual(TEXT("Repeated entry is a successful no-op"), RunRequest(true, Pawn), EStateTreeRunStatus::Succeeded);
	TestTrue(TEXT("Leaving the entry state does not implicitly exit combat"), Pawn->CombatComponent->IsInCombat());
	TestEqual(TEXT("Exit succeeds"), RunRequest(false, Pawn), EStateTreeRunStatus::Succeeded);
	TestEqual(TEXT("Repeated exit is a successful no-op"), RunRequest(false, Pawn), EStateTreeRunStatus::Succeeded);
	TestEqual(TEXT("Only actual state changes notify"), Notifications, 2);
	TestEqual(TEXT("Missing actor fails closed"), RunRequest(true, nullptr), EStateTreeRunStatus::Failed);
	AActor* MissingComponent = Fixture.World->SpawnActor<AActor>(Fixture.SpawnParameters);
	TestEqual(TEXT("Missing combat component fails closed"), RunRequest(false, MissingComponent), EStateTreeRunStatus::Failed);
	const FGameplayTag Dead = FGameplayTag::RequestGameplayTag(TEXT("Character.State.Dead"));
	FStructProperty* DeadProperty = FindFProperty<FStructProperty>(UCombatComponent::StaticClass(), TEXT("DeadTag"));
	if (TestNotNull(TEXT("Death tag property exists"), DeadProperty))
	{
		*DeadProperty->ContainerPtrToValuePtr<FGameplayTag>(Pawn->CombatComponent) = Dead;
		Pawn->AbilitySystemComponent->AddLooseGameplayTag(Dead);
		TestEqual(TEXT("A dead actor cannot enter combat"), RunRequest(true, Pawn), EStateTreeRunStatus::Failed);
		TestEqual(TEXT("A dead actor can ensure combat is exited"), RunRequest(false, Pawn), EStateTreeRunStatus::Succeeded);
		Pawn->AbilitySystemComponent->RemoveLooseGameplayTag(Dead);
	}
	Pawn->CombatComponent->OnCombatStateChanged.Remove(Subscription);
	Controller->UnPossess();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStateTreeAIEnemySearchTimeout, "IronicRPG.RPGAI.StateTree.EnemySearchTimeout",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStateTreeAIEnemySearchTimeout::RunTest(const FString& Parameters)
{
	UStateTree* Tree = LoadObject<UStateTree>(nullptr, TEXT("/Game/Characters/Enemies/AI/ST_Enemy.ST_Enemy"));
	if (!TestNotNull(TEXT("The production enemy StateTree loads"), Tree)) { return false; }
	const auto Duration = Tree->GetDefaultParameters().GetValueFloat(TEXT("SearchDuration"));
	if (!TestTrue(TEXT("The enemy search has a finite positive duration"), Duration.IsValid() && Duration.GetValue() > 0.0f && FMath::IsFinite(Duration.GetValue())))
	{
		return false;
	}
	FStateTreeAIWorld Fixture;
	ARPGAIController* Controller = Fixture.World->SpawnActor<ARPGAIController>(Fixture.SpawnParameters);
	AStateTreeAITestCharacter* Pawn = Fixture.World->SpawnActor<AStateTreeAITestCharacter>(Fixture.SpawnParameters);
	Controller->Possess(Pawn);
	Pawn->CombatComponent->RequestEnterCombat();
	FStateTreeInstanceData Instance;
	FStateTreeExecutionContext Context(*Controller, *Tree, Instance);
	Context.SetContextDataByName(TEXT("AIController"), FStateTreeDataView(Controller));
	Context.SetContextDataByName(TEXT("Actor"), FStateTreeDataView(Pawn));
	Context.Start();
	Context.Tick(0.1f);
	TestTrue(TEXT("Without a sight clue the enemy reaches SearchTarget"), Context.GetActiveStateName().EndsWith(TEXT("SearchTarget")));
	const int32 TickCount = FMath::CeilToInt((Duration.GetValue() + 1.0f) / 0.1f);
	for (int32 Index = 0; Index < TickCount; ++Index)
	{
		Fixture.World->Tick(LEVELTICK_All, 0.1f);
		Context.Tick(0.1f);
	}
	TestFalse(TEXT("Without a target the enemy exits combat after the search delay"), Pawn->CombatComponent->IsInCombat());
	TestTrue(TEXT("After search timeout the enemy stays Idle instead of restarting search"), Context.GetActiveStateName().EndsWith(TEXT("Idle")));
	Context.Stop();
	Controller->UnPossess();
	return true;
}


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStrafeSlotReservations, "IronicRPG.RPGAI.StateTree.Strafe.Reservations",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStrafeSlotReservations::RunTest(const FString& Parameters)
{
	FStateTreeAIWorld Fixture;
	UStrafeSlotSubsystem* Slots = Fixture.World->GetSubsystem<UStrafeSlotSubsystem>();
	AActor* Target = Fixture.World->SpawnActor<AActor>(Fixture.SpawnParameters);
	AActor* OtherTarget = Fixture.World->SpawnActor<AActor>(Fixture.SpawnParameters);
	APawn* First = Fixture.World->SpawnActor<APawn>(Fixture.SpawnParameters);
	APawn* Second = Fixture.World->SpawnActor<APawn>(Fixture.SpawnParameters);
	const FVector Position(300.0f, 0.0f, 0.0f);
	TestTrue(TEXT("First attacker reserves its slot"), Slots->Reserve(Target, First, 0, Position, 50.0f));
	TestFalse(TEXT("Second attacker cannot claim the same slot"), Slots->Reserve(Target, Second, 0, Position, 50.0f));
	TestFalse(TEXT("Different targets still cannot reserve overlapping world positions"), Slots->Reserve(OtherTarget, Second, 1, Position, 50.0f));
	TestTrue(TEXT("The same owner can reserve a destination during a switch"), Slots->Reserve(Target, First, 1, FVector(220.0f, 220.0f, 0.0f), 50.0f));
	Slots->Release(First, 1);
	TestTrue(TEXT("Committing the switch releases the source"), Slots->Reserve(Target, Second, 0, Position, 50.0f));
	TestFalse(TEXT("Committing preserves destination ownership"), Slots->Reserve(Target, Second, 1, FVector(220.0f, 220.0f, 0.0f), 50.0f));
	First->Destroy();
	TestTrue(TEXT("Destroyed owners do not leave a slot occupied"), Slots->Reserve(Target, Second, 1, FVector(220.0f, 220.0f, 0.0f), 50.0f));
	Slots->Release(Second);
	Slots->Release(Second);
	TestTrue(TEXT("Repeated release remains safe"), Slots->Reserve(Target, Fixture.World->SpawnActor<APawn>(Fixture.SpawnParameters), 1,
		FVector(220.0f, 220.0f, 0.0f), 50.0f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStrafeGeometry, "IronicRPG.RPGAI.StateTree.Strafe.DistanceAndArc",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStrafeGeometry::RunTest(const FString& Parameters)
{
	using namespace UE::IronicRPG::Strafe;
	const FVector Center(100.0f, 200.0f, 0.0f);
	const FVector AtRange = Center + FVector(270.0f, 0.0f, 80.0f);
	const FVector Arc = Step(AtRange, Center, 2, 220.0f, 320.0f, 60.0f);
	TestTrue(TEXT("Lateral motion preserves acceptable radius"), FMath::IsNearlyEqual(FVector::Dist2D(Arc, Center), 270.0f, 0.1f));
	TestTrue(TEXT("A far slot advances along a short arc instead of crossing the target"), Arc.X > Center.X + 250.0f && Arc.Y > Center.Y);
	TestEqual(TEXT("Movement retains character height"), Arc.Z, AtRange.Z);
	TestTrue(TEXT("Too close moves outward"), FVector::Dist2D(Step(Center + FVector(100.0f, 0.0f, 0.0f), Center, 0, 220, 320, 60), Center) > 100.0f);
	TestTrue(TEXT("Too far moves inward"), FVector::Dist2D(Step(Center + FVector(500.0f, 0.0f, 0.0f), Center, 0, 220, 320, 60), Center) < 500.0f);
	TestFalse(TEXT("Coincident centers produce a finite escape destination"), Step(Center, Center, 0, 220, 320, 60).ContainsNaN());
	return true;
}

namespace
{
	UStateTree* MakeStrafeTree(FAutomationTestBase& Test, AActor* Target, float MinDistance = 220.0f, float MaxDistance = 320.0f)
	{
		UStateTree* Tree = NewObject<UStateTree>();
		UStateTreeEditorData* Editor = NewObject<UStateTreeEditorData>(Tree);
		Tree->EditorData = Editor;
		Editor->Schema = NewObject<UStateTreeAIComponentSchema>(Editor);
		UStateTreeState& Root = Editor->AddSubTree(TEXT("Root"));
		auto& Task = Root.AddTask<FStateTreeStrafeAroundPlayerTask>();
		FStructProperty* ParameterProperty = FindFProperty<FStructProperty>(UStateTreeEditorData::StaticClass(), TEXT("RootParameterPropertyBag"));
		ParameterProperty->ContainerPtrToValuePtr<FInstancedPropertyBag>(Editor)->AddProperty(TEXT("Target"), EPropertyBagPropertyType::Object, AActor::StaticClass());
		Editor->AddPropertyBinding(FPropertyBindingPath(Editor->GetRootParametersGuid(), TEXT("Target")), FPropertyBindingPath(Task.ID, TEXT("TargetActor")));
		Task.GetInstanceData().MinTargetDistance = MinDistance;
		Task.GetInstanceData().MaxTargetDistance = MaxDistance;
		Root.AddTransition(EStateTreeTransitionTrigger::OnStateFailed, EStateTreeTransitionType::Failed);
		for (const FStateTreeExternalDataDesc& Desc : Editor->Schema->GetContextDataDescs())
		{
			if (Desc.Name == TEXT("AIController"))
			{
				Editor->AddPropertyBinding(FPropertyBindingPath(Desc.ID), FPropertyBindingPath(Task.ID, TEXT("AIController")));
			}
		}
		FStateTreeCompilerLog Log;
		FStateTreeCompiler Compiler(Log);
		const bool bCompiled = Compiler.Compile(*Tree);
		if (!bCompiled) { Log.DumpToLog(LogTemp); }
		return Test.TestTrue(TEXT("Strafe tree compiles with AI context"), bCompiled) ? Tree : nullptr;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStrafeLifetime, "IronicRPG.RPGAI.StateTree.Strafe.Lifetime",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStrafeLifetime::RunTest(const FString& Parameters)
{
	FStateTreeAIWorld Fixture(true, true);
	AAIController* Controller = Fixture.World->SpawnActor<AAIController>(Fixture.SpawnParameters);
	ACharacter* Pawn = Fixture.World->SpawnActor<ACharacter>(Fixture.SpawnParameters);
	AActor* Target = Fixture.World->SpawnActor<AActor>(Fixture.SpawnParameters);
	AActor* PreviousFocus = Fixture.World->SpawnActor<AActor>(Fixture.SpawnParameters);
	Controller->Possess(Pawn);
	Controller->SetFocus(PreviousFocus);
	UCharacterMovementComponent* Movement = Pawn->GetCharacterMovement();
	Movement->SetMovementMode(MOVE_Walking);
	Movement->MaxWalkSpeed = 500.0f;
	Movement->bOrientRotationToMovement = true;
	Movement->bUseControllerDesiredRotation = false;
	UStateTree* Tree = MakeStrafeTree(*this, Target);
	if (!Tree) { return false; }
	FInstancedPropertyBag RuntimeParameters = Tree->GetDefaultParameters();
	RuntimeParameters.SetValueObject(TEXT("Target"), Target);
	FStateTreeInstanceData Instance;
	FStateTreeExecutionContext Context(*Controller, *Tree, Instance);
	Context.SetContextDataByName(TEXT("AIController"), FStateTreeDataView(Controller));
	Context.SetContextDataByName(TEXT("Actor"), FStateTreeDataView(Pawn));
	TestEqual(TEXT("A valid task waits safely when no navigation slot is available"), Context.Start(RuntimeParameters.GetValue()), EStateTreeRunStatus::Running);
	TestEqual(TEXT("Speed is applied"), Movement->MaxWalkSpeed, 180.0f);
	TestEqual(TEXT("Character faces its target"), Controller->GetFocusActor(), Target);
	Context.Stop();
	TestEqual(TEXT("Stopping restores walking speed"), Movement->MaxWalkSpeed, 500.0f);
	TestTrue(TEXT("Stopping restores orientation"), Movement->bOrientRotationToMovement && !Movement->bUseControllerDesiredRotation);
	TestEqual(TEXT("Stopping restores prior focus"), Controller->GetFocusActor(), PreviousFocus);
	TestEqual(TEXT("Task can restart"), Context.Start(RuntimeParameters.GetValue()), EStateTreeRunStatus::Running);
	Target->Destroy();
	TestEqual(TEXT("Destroyed target fails the task"), Context.Tick(0.1f), EStateTreeRunStatus::Failed);
	TestEqual(TEXT("Failure restores speed"), Movement->MaxWalkSpeed, 500.0f);
	TestEqual(TEXT("Target destruction restores previous focus"), Controller->GetFocusActor(), PreviousFocus);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStrafeDeadTarget, "IronicRPG.RPGAI.StateTree.Strafe.DeadTarget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStrafeDeadTarget::RunTest(const FString& Parameters)
{
	FStateTreeAIWorld Fixture(true, true);
	AAIController* Controller = Fixture.World->SpawnActor<AAIController>(Fixture.SpawnParameters);
	ACharacter* Pawn = Fixture.World->SpawnActor<ACharacter>(Fixture.SpawnParameters);
	AStateTreeAITestCharacter* Target = Fixture.World->SpawnActor<AStateTreeAITestCharacter>(Fixture.SpawnParameters);
	Controller->Possess(Pawn);
	Pawn->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
	UStateTree* Tree = MakeStrafeTree(*this, Target);
	if (!Tree) { return false; }
	FInstancedPropertyBag Params(Tree->GetDefaultParameters());
	Params.SetValueObject(TEXT("Target"), Target);
	FStateTreeInstanceData Instance;
	FStateTreeExecutionContext Context(*Controller, *Tree, Instance);
	Context.SetContextDataByName(TEXT("AIController"), FStateTreeDataView(Controller));
	Context.SetContextDataByName(TEXT("Actor"), FStateTreeDataView(Pawn));
	TestEqual(TEXT("Positioning starts with a living target"), Context.Start(Params.GetValue()), EStateTreeRunStatus::Running);
	Target->AbilitySystemComponent->AddLooseGameplayTag(FGameplayTag::RequestGameplayTag(TEXT("Character.State.Dead")));
	TestEqual(TEXT("Positioning fails on a dead target even if its bound Actor still exists"), Context.Tick(0.1f), EStateTreeRunStatus::Failed);
	TestNull(TEXT("Death stops the owned target focus"), Controller->GetFocusActor());
	Context.Stop();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStrafeInvalidSettings, "IronicRPG.RPGAI.StateTree.Strafe.InvalidSettings",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStrafeInvalidSettings::RunTest(const FString& Parameters)
{
	FStateTreeAIWorld Fixture(true, true);
	AAIController* Controller = Fixture.World->SpawnActor<AAIController>(Fixture.SpawnParameters);
	ACharacter* Pawn = Fixture.World->SpawnActor<ACharacter>(Fixture.SpawnParameters);
	AActor* Target = Fixture.World->SpawnActor<AActor>(Fixture.SpawnParameters);
	Controller->Possess(Pawn);
	Pawn->GetCharacterMovement()->MaxWalkSpeed = 500.0f;
	UStateTree* Tree = MakeStrafeTree(*this, Target, 400.0f, 200.0f);
	if (!Tree) { return false; }
	FInstancedPropertyBag RuntimeParameters = Tree->GetDefaultParameters();
	RuntimeParameters.SetValueObject(TEXT("Target"), Target);
	FStateTreeInstanceData Instance;
	FStateTreeExecutionContext Context(*Controller, *Tree, Instance);
	Context.SetContextDataByName(TEXT("AIController"), FStateTreeDataView(Controller));
	Context.SetContextDataByName(TEXT("Actor"), FStateTreeDataView(Pawn));
	Context.Start(RuntimeParameters.GetValue());
	TestEqual(TEXT("Inverted distance range fails on the first transition update"), Context.Tick(0.1f), EStateTreeRunStatus::Failed);
	TestEqual(TEXT("Invalid settings leave movement unchanged"), Pawn->GetCharacterMovement()->MaxWalkSpeed, 500.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStrafeCrowdedRecovery, "IronicRPG.RPGAI.StateTree.Strafe.CrowdedRecovery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStrafeCrowdedRecovery::RunTest(const FString& Parameters)
{
	FStateTreeAIWorld Fixture;
	AActor* Target = Fixture.World->SpawnActor<AActor>(Fixture.SpawnParameters);
	ACharacter* First = Fixture.World->SpawnActor<ACharacter>(FVector(270, -40, 100), FRotator::ZeroRotator, Fixture.SpawnParameters);
	ACharacter* Second = Fixture.World->SpawnActor<ACharacter>(FVector(270, 40, 100), FRotator::ZeroRotator, Fixture.SpawnParameters);
	First->GetCapsuleComponent()->SetCapsuleSize(42, 88);
	Second->GetCapsuleComponent()->SetCapsuleSize(42, 88);
	const auto Project = [](const FVector& Requested, FVector& Out) { Out = Requested; return true; };
	for (ACharacter* Character : { First, Second })
	{
		ACharacter* Peer = Character == First ? Second : First;
		FVector Goal;
		const bool bFound = UE::IronicRPG::Strafe::FindLocalGoal(*Character, *Target, Character->GetActorLocation(), 220, 60, 20, Project, Goal);
		TestTrue(TEXT("A crowded character can escape even while holding its slot"), bFound);
		if (bFound)
		{
			TestTrue(TEXT("Escape increases separation"), FVector::Dist2D(Goal, Peer->GetActorLocation()) > 100);
			TestTrue(TEXT("Escape preserves minimum target distance"), FVector::Dist2D(Goal, Target->GetActorLocation()) >= 220);
		}
	}
	FVector Goal;
	AActor* WallActor = Fixture.World->SpawnActor<AActor>(Fixture.SpawnParameters);
	UBoxComponent* Wall = NewObject<UBoxComponent>(WallActor);
	WallActor->SetRootComponent(Wall);
	Wall->SetBoxExtent(FVector(100, 10, 100));
	Wall->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
	Wall->SetCollisionObjectType(ECC_WorldStatic);
	Wall->SetCollisionResponseToAllChannels(ECR_Block);
	Wall->RegisterComponent();
	WallActor->SetActorLocation(FVector(270, -110, 100));
	const bool bBypassesWall = UE::IronicRPG::Strafe::FindLocalGoal(*First, *Target, First->GetActorLocation(), 220, 60, 20, Project, Goal);
	if (bBypassesWall)
	{
		FHitResult Hit;
		FCollisionQueryParams Query(SCENE_QUERY_STAT(StrafeWallTest), false, First);
		Query.AddIgnoredActor(Second);
		TestFalse(TEXT("Recovery does not pass through a wall"), Fixture.World->SweepSingleByChannel(Hit, First->GetActorLocation(), Goal,
			FQuat::Identity, ECC_Pawn, FCollisionShape::MakeCapsule(40, 86), Query));
	}
	WallActor->Destroy();
	TestFalse(TEXT("Recovery requires a projected navigable goal"), UE::IronicRPG::Strafe::FindLocalGoal(*First, *Target,
		First->GetActorLocation(), 220, 60, 20, [](const FVector&, FVector&) { return false; }, Goal));
	Second->Destroy();
	TestTrue(TEXT("An isolated character can hold position"), UE::IronicRPG::Strafe::FindLocalGoal(*First, *Target,
		First->GetActorLocation(), 220, 60, 20, Project, Goal));
	TestTrue(TEXT("Holding does not cause unnecessary motion"), Goal.Equals(First->GetActorLocation()));
	{
		FStateTreeAIWorld Cluster;
		AActor* ClusterTarget = Cluster.World->SpawnActor<AActor>(Cluster.SpawnParameters);
		TArray<ACharacter*> Characters;
		for (int32 Index = 0; Index < 3; ++Index)
		{
			ACharacter* Character = Cluster.World->SpawnActor<ACharacter>(FVector(270, 0, 100), FRotator::ZeroRotator, Cluster.SpawnParameters);
			Character->GetCapsuleComponent()->SetCapsuleSize(42, 88);
			Characters.Add(Character);
		}
		TArray<FVector> Goals;
		for (ACharacter* Character : Characters)
		{
			FVector ClusterGoal;
			if (TestTrue(TEXT("All three initially overlapping characters can choose a recovery goal"),
				UE::IronicRPG::Strafe::FindLocalGoal(*Character, *ClusterTarget, Character->GetActorLocation(), 220, 60, 20, Project, ClusterGoal)))
			{
				for (const FVector& Previous : Goals)
				{
					TestTrue(TEXT("Simultaneous recovery destinations have separate capsule space"), FVector::Dist2D(Previous, ClusterGoal) >= 104);
				}
				Goals.Add(ClusterGoal);
			}
		}
	}
	{
		FStateTreeAIWorld Convergence;
		AActor* SharedTarget = Convergence.World->SpawnActor<AActor>(Convergence.SpawnParameters);
		ACharacter* Left = Convergence.World->SpawnActor<ACharacter>(FVector(270, -100, 100), FRotator::ZeroRotator, Convergence.SpawnParameters);
		ACharacter* Right = Convergence.World->SpawnActor<ACharacter>(FVector(270, 100, 100), FRotator::ZeroRotator, Convergence.SpawnParameters);
		Left->GetCapsuleComponent()->SetCapsuleSize(42, 88);
		Right->GetCapsuleComponent()->SetCapsuleSize(42, 88);
		const FVector SharedGoal(330, 0, 100);
		FVector LeftGoal, RightGoal;
		TestTrue(TEXT("First mover can claim a clear local destination"), UE::IronicRPG::Strafe::FindLocalGoal(*Left, *SharedTarget,
			SharedGoal, 220, 60, 20, Project, LeftGoal));
		TestTrue(TEXT("Second mover can choose a different clear destination"), UE::IronicRPG::Strafe::FindLocalGoal(*Right, *SharedTarget,
			SharedGoal, 220, 60, 20, Project, RightGoal));
		TestTrue(TEXT("Clear individual sweeps cannot claim the same destination"), FVector::Dist2D(LeftGoal, RightGoal) >= 104);
		UStrafeSlotSubsystem* Pool = Convergence.World->GetSubsystem<UStrafeSlotSubsystem>();
		TestFalse(TEXT("Other owners cannot overwrite the first local goal"), Pool->ReserveLocalGoal(Right, LeftGoal, 52));
		Pool->ReleaseLocalGoal(Left);
		TestTrue(TEXT("Stopping releases the local goal"), Pool->ReserveLocalGoal(Right, LeftGoal, 52));
		Right->Destroy();
		TestTrue(TEXT("Destroyed owners release local destinations"), Pool->ReserveLocalGoal(Left, LeftGoal, 52));
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStrafeHolding, "IronicRPG.RPGAI.StateTree.Strafe.HoldingHysteresis",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStrafeHolding::RunTest(const FString& Parameters)
{
	using namespace UE::IronicRPG::Strafe;
	bool bAngle = false;
	bool bDistance = false;
	UpdateCorrection(bAngle, bDistance, 270, 15, 220, 320, 20, 8, 20, false);
	TestFalse(TEXT("A settled owner tolerates small angular drift"), bAngle);
	UpdateCorrection(bAngle, bDistance, 270, 15, 220, 320, 20, 8, 20, true);
	TestTrue(TEXT("Deliberate slot changes bypass the holding threshold"), bAngle);
	UpdateCorrection(bAngle, bDistance, 270, 8, 220, 320, 20, 8, 20, true);
	TestFalse(TEXT("Slot change arrives at the stop threshold"), bAngle);
	UpdateCorrection(bAngle, bDistance, 321, 0, 220, 320, 20, 8, 20, false);
	TestTrue(TEXT("Exceeding the maximum starts distance correction"), bDistance);
	UpdateCorrection(bAngle, bDistance, 310, 0, 220, 320, 20, 8, 20, false);
	TestTrue(TEXT("The outer inset prevents repeated correction stops"), bDistance);
	UpdateCorrection(bAngle, bDistance, 300, 0, 220, 320, 20, 8, 20, false);
	TestFalse(TEXT("Correction stops at the inner boundary"), bDistance);
	UpdateCorrection(bAngle, bDistance, 219, 0, 220, 220, 20, 8, 100, false);
	UpdateCorrection(bAngle, bDistance, 220, 0, 220, 220, 20, 8, 100, false);
	TestFalse(TEXT("A zero-width band clamps the inset and can settle"), bDistance);
	const FVector Position(230, 40, 100);
	const FVector Goal = Step(Position, FVector::ZeroVector, 0, 220, 320, 30, false, true);
	TestTrue(TEXT("Distance-only movement preserves the current bearing"),
		FMath::IsNearlyEqual(FMath::Atan2(Position.Y, Position.X), FMath::Atan2(Goal.Y, Goal.X)));
	TestTrue(TEXT("Distance correction advances within the allowed band"), Goal.Size2D() > Position.Size2D());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPositioningPhases, "IronicRPG.RPGAI.StateTree.Strafe.PositioningPhases",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPositioningPhases::RunTest(const FString& Parameters)
{
	using enum ECombatPositioningPhase;
	const auto Select = [](ECombatPositioningPhase Previous, float Distance)
	{
		return UE::IronicRPG::Strafe::SelectPhase(Previous, Distance, 600, 800, 450, 550);
	};
	TestEqual(TEXT("Far characters pursue without taking a slot"), Select(Chase, 900), Chase);
	TestEqual(TEXT("Positioning begins before reaching the 320cm distance band"), Select(Chase, 600), Approach);
	TestEqual(TEXT("Local movement starts early"), Select(Approach, 450), Strafe);
	TestEqual(TEXT("The local phase tolerates small outward movement"), Select(Strafe, 500), Strafe);
	TestEqual(TEXT("Approach resumes before returning to far pursuit"), Select(Strafe, 550), Approach);
	TestEqual(TEXT("Slot ownership survives movement past the entry distance"), Select(Approach, 700), Approach);
	TestEqual(TEXT("Large separation releases positioning"), Select(Approach, 801), Chase);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPositioningLifecycle, "IronicRPG.RPGAI.StateTree.Strafe.PositioningLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPositioningLifecycle::RunTest(const FString& Parameters)
{
	FStateTreeAIWorld Fixture(true, true);
	AAIController* Controller = Fixture.World->SpawnActor<AAIController>(Fixture.SpawnParameters);
	ACharacter* Pawn = Fixture.World->SpawnActor<ACharacter>(FVector(900, 0, 100), FRotator::ZeroRotator, Fixture.SpawnParameters);
	AActor* Target = Fixture.World->SpawnActor<AActor>(Fixture.SpawnParameters);
	USceneComponent* TargetRoot = NewObject<USceneComponent>(Target);
	Target->SetRootComponent(TargetRoot);
	TargetRoot->RegisterComponent();
	APawn* Other = Fixture.World->SpawnActor<APawn>(Fixture.SpawnParameters);
	Controller->Possess(Pawn);
	Pawn->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
	Pawn->GetCharacterMovement()->MaxWalkSpeed = 500;
	UStateTree* Tree = MakeStrafeTree(*this, Target);
	if (!Tree) { return false; }
	FInstancedPropertyBag Params = Tree->GetDefaultParameters();
	Params.SetValueObject(TEXT("Target"), Target);
	FStateTreeInstanceData Instance;
	FStateTreeExecutionContext Context(*Controller, *Tree, Instance);
	Context.SetContextDataByName(TEXT("AIController"), FStateTreeDataView(Controller));
	Context.SetContextDataByName(TEXT("Actor"), FStateTreeDataView(Pawn));
	Context.Start(Params.GetValue());
	FStateTreeStrafeAroundPlayerInstanceData* Data = nullptr;
	for (int32 Index = 0; Index < Instance.Num(); ++Index)
	{
		if (!Instance.IsObject(Index) && Instance.GetMutableStruct(Index).GetScriptStruct() == FStateTreeStrafeAroundPlayerInstanceData::StaticStruct())
		{
			Data = Instance.GetMutableStruct(Index).GetPtr<FStateTreeStrafeAroundPlayerInstanceData>();
		}
	}
	if (!TestNotNull(TEXT("The persistent positioning instance is available"), Data)) { Context.Stop(); return false; }
	TestEqual(TEXT("Far pursuit uses approach speed"), Pawn->GetCharacterMovement()->MaxWalkSpeed, 450.0f);
	TestEqual(TEXT("Far pursuit owns no combat slot"), Data->SlotIndex, INDEX_NONE);
	Pawn->SetActorLocation(FVector(590, 0, 100));
	Context.Tick(0.2f);
	TestEqual(TEXT("Approach starts early in the same state"), Data->Phase, ECombatPositioningPhase::Approach);
	UStrafeSlotSubsystem* Slots = Fixture.World->GetSubsystem<UStrafeSlotSubsystem>();
	const FVector SlotPosition(270, 0, 0);
	TestTrue(TEXT("The approaching owner can hold a slot"), Slots->Reserve(Target, Pawn, 0, SlotPosition, 62));
	Data->SlotIndex = 0;
	Pawn->SetActorLocation(FVector(400, 0, 100));
	Context.Tick(0.2f);
	TestEqual(TEXT("Approach becomes strafe without reentering the state"), Data->Phase, ECombatPositioningPhase::Strafe);
	TestEqual(TEXT("Local movement uses strafe speed"), Pawn->GetCharacterMovement()->MaxWalkSpeed, 180.0f);
	TestEqual(TEXT("The same slot survives the phase change"), Data->SlotIndex, 0);
	TestFalse(TEXT("Another owner cannot steal that slot"), Slots->Reserve(Target, Other, 0, SlotPosition, 62));
	Pawn->SetActorLocation(FVector(270, 0, 100));
	Target->SetActorLocation(FVector(0, 50, 0));
	Data->SlotTimeRemaining = 10.0f;
	Context.Tick(0.2f);
	TestTrue(TEXT("Small target movement keeps the slot dwell timer running"), Data->SlotTimeRemaining < 10.0f);
	TestFalse(TEXT("Small target movement does not correct the angle"), Data->bCorrectAngle);
	Target->SetActorLocation(FVector(0, 100, 0));
	Context.Tick(0.2f);
	TestTrue(TEXT("A large angular offset starts correction"), Data->bCorrectAngle);
	Target->SetActorLocation(FVector(0, 90, 0));
	Context.Tick(0.2f);
	TestTrue(TEXT("Correction continues inside the start threshold"), Data->bCorrectAngle);
	Target->SetActorLocation(FVector(0, 30, 0));
	Context.Tick(0.2f);
	TestFalse(TEXT("Correction stops inside the arrival threshold"), Data->bCorrectAngle);
	Target->SetActorLocation(FVector::ZeroVector);
	Pawn->SetActorLocation(FVector(210, 0, 100));
	Context.Tick(0.2f);
	TestTrue(TEXT("Unsafe proximity starts immediate distance correction"), Data->bCorrectDistance);
	TestFalse(TEXT("Distance correction does not force an angular correction"), Data->bCorrectAngle);
	Pawn->SetActorLocation(FVector(230, 0, 100));
	Context.Tick(0.2f);
	TestTrue(TEXT("Distance correction continues until inside the inset"), Data->bCorrectDistance);
	Pawn->SetActorLocation(FVector(245, 0, 100));
	Context.Tick(0.2f);
	TestFalse(TEXT("Distance correction stops within the inner band"), Data->bCorrectDistance);
	Pawn->SetActorLocation(FVector(700, 0, 100));
	Context.Tick(0.2f);
	TestEqual(TEXT("A moving target resumes approach while preserving positioning"), Data->Phase, ECombatPositioningPhase::Approach);
	TestEqual(TEXT("Approach restores its configured speed"), Pawn->GetCharacterMovement()->MaxWalkSpeed, 450.0f);
	TestFalse(TEXT("Approach still owns the previous slot"), Slots->Reserve(Target, Other, 0, SlotPosition, 62));
	Pawn->SetActorLocation(FVector(900, 0, 100));
	Context.Tick(0.2f);
	TestEqual(TEXT("Large separation resumes far pursuit"), Data->Phase, ECombatPositioningPhase::Chase);
	TestTrue(TEXT("Far pursuit releases the positioning slot"), Slots->Reserve(Target, Other, 0, SlotPosition, 62));
	Context.Stop();
	TestEqual(TEXT("Exit restores the original speed"), Pawn->GetCharacterMovement()->MaxWalkSpeed, 500.0f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPositioningMovementLock, "IronicRPG.RPGAI.StateTree.Strafe.MovementLockRecovery",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPositioningMovementLock::RunTest(const FString& Parameters)
{
	for (bool bLockedOnEntry : { false, true })
	{
		FStateTreeAIWorld Fixture(true, true);
		AAIController* Controller = Fixture.World->SpawnActor<AAIController>(Fixture.SpawnParameters);
		ACharacter* Pawn = Fixture.World->SpawnActor<ACharacter>(FVector(270, 0, 100), FRotator::ZeroRotator, Fixture.SpawnParameters);
		AActor* Target = Fixture.World->SpawnActor<AActor>(Fixture.SpawnParameters);
		Controller->Possess(Pawn);
		UCharacterMovementComponent* Movement = Pawn->GetCharacterMovement();
		Movement->SetMovementMode(bLockedOnEntry ? MOVE_None : MOVE_Walking);
		Movement->MaxWalkSpeed = 500;
		UStateTree* Tree = MakeStrafeTree(*this, Target);
		if (!Tree) { return false; }
		FInstancedPropertyBag Params = Tree->GetDefaultParameters();
		Params.SetValueObject(TEXT("Target"), Target);
		FStateTreeInstanceData Instance;
		FStateTreeExecutionContext Context(*Controller, *Tree, Instance);
		Context.SetContextDataByName(TEXT("AIController"), FStateTreeDataView(Controller));
		Context.SetContextDataByName(TEXT("Actor"), FStateTreeDataView(Pawn));
		Context.Start(Params.GetValue());
		TestEqual(TEXT("Positioning survives entering during a temporary hit reaction"), Context.Tick(0.1f), EStateTreeRunStatus::Running);
		FStateTreeStrafeAroundPlayerInstanceData* Data = nullptr;
		for (int32 Index = 0; Index < Instance.Num(); ++Index)
		{
			if (!Instance.IsObject(Index) && Instance.GetMutableStruct(Index).GetScriptStruct() == FStateTreeStrafeAroundPlayerInstanceData::StaticStruct())
			{
				Data = Instance.GetMutableStruct(Index).GetPtr<FStateTreeStrafeAroundPlayerInstanceData>();
			}
		}
		if (!TestNotNull(TEXT("The positioning instance survives hit recovery"), Data)) { Context.Stop(); return false; }
		UStrafeSlotSubsystem* Slots = Fixture.World->GetSubsystem<UStrafeSlotSubsystem>();
		Data->SlotIndex = 0;
		Data->SourceSlot = 1;
		Data->SlotTimeRemaining = 3.0f;
		Slots->Reserve(Target, Pawn, 0, FVector(270, 0, 0), 62);
		Slots->Reserve(Target, Pawn, 1, Pawn->GetActorLocation(), 62);
		Movement->SetMovementMode(MOVE_None);
		for (int32 Index = 0; Index < 8; ++Index)
		{
			Fixture.World->Tick(LEVELTICK_TimeOnly, 0.5f);
			TestEqual(TEXT("A hit reaction pauses rather than completes positioning"), Context.Tick(0.5f), EStateTreeRunStatus::Running);
		}
		APawn* Other = Fixture.World->SpawnActor<APawn>(Fixture.SpawnParameters);
		TestFalse(TEXT("A long movement lock renews the destination slot"), Slots->Reserve(Target, Other, 0, FVector(270, 0, 0), 62));
		TestFalse(TEXT("A long movement lock renews the source slot"), Slots->Reserve(Target, Other, 1, Pawn->GetActorLocation(), 62));
		TestEqual(TEXT("Movement locks pause the slot dwell timer"), Data->SlotTimeRemaining, 3.0f);
		TestTrue(TEXT("The temporary movement lock preserves action configuration"), Data->bConfigured);
		TestEqual(TEXT("The positioning task does not release the ability movement lock"), Movement->MovementMode.GetValue(), MOVE_None);
		TestNull(TEXT("The paused action owns no movement request"), Data->MoveTask.Get());
		Movement->SetMovementMode(MOVE_Walking);
		TestEqual(TEXT("Positioning resumes after the hit reaction without reentering"), Context.Tick(0.1f), EStateTreeRunStatus::Running);
		TestEqual(TEXT("Recovery retains strafe speed"), Movement->MaxWalkSpeed, 180.0f);
		TestEqual(TEXT("Recovery retains target focus"), Controller->GetFocusActor(), Target);
		Target->Destroy();
		TestEqual(TEXT("A real target loss still fails positioning"), Context.Tick(0.1f), EStateTreeRunStatus::Failed);
		Context.Stop();
		TestEqual(TEXT("Exit restores the previous speed"), Movement->MaxWalkSpeed, 500.0f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPositioningAssetWiring, "IronicRPG.RPGAI.StateTree.PositioningAssetWiring",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPositioningAssetWiring::RunTest(const FString& Parameters)
{
	UStateTree* Tree = LoadObject<UStateTree>(nullptr, TEXT("/Game/Characters/Enemies/AI/ST_Enemy.ST_Enemy"));
	if (!TestNotNull(TEXT("The enemy tree loads"), Tree)) { return false; }
	UStateTreeEditorData* Editor = Cast<UStateTreeEditorData>(Tree->EditorData);
	if (!TestNotNull(TEXT("The enemy tree contains editable data"), Editor)) { return false; }
	UStateTreeState* Chase = nullptr;
	UStateTreeState* Find = nullptr;
	UStateTreeState* Search = nullptr;
	TFunction<void(UStateTreeState*)> Walk = [&](UStateTreeState* State)
	{
		if (State->Name == TEXT("Chase")) { Chase = State; }
		if (State->Name == TEXT("FindTargetToChase")) { Find = State; }
		if (State->Name == TEXT("Search")) { Search = State; }
		for (UStateTreeState* Child : State->Children) { Walk(Child); }
	};
	for (UStateTreeState* Root : Editor->SubTrees) { Walk(Root); }
	if (!Chase || !Find || !Search || Chase->Tasks.Num() != 1) { AddError(TEXT("Unexpected enemy positioning layout")); return false; }
	TestTrue(TEXT("Chase uses persistent combat positioning"), Chase->Tasks[0].Node.GetScriptStruct() == FStateTreeStrafeAroundPlayerTask::StaticStruct());
	TestNotNull(TEXT("Positioning binds the visible engagement target"),
		Editor->GetPropertyEditorBindings()->FindBinding(FPropertyBindingPath(Chase->Tasks[0].ID, TEXT("TargetActor"))));
	TestNotNull(TEXT("Positioning binds its controller context"),
		Editor->GetPropertyEditorBindings()->FindBinding(FPropertyBindingPath(Chase->Tasks[0].ID, TEXT("AIController"))));
	TestTrue(TEXT("Positioning failure can reselect through Search"), Chase->Transitions.ContainsByPredicate([](const FStateTreeTransition& Item)
	{
		return Item.bTransitionEnabled && Item.Trigger == EStateTreeTransitionTrigger::OnStateFailed && Item.State.Name == TEXT("Search");
	}));
	for (const FStateTreeTransition& Transition : Find->Transitions)
	{
		if (Transition.State.Name == TEXT("Melee")) { TestFalse(TEXT("Slot ownership is not interrupted by the old melee handoff"), Transition.bTransitionEnabled); }
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPositioningContactHold, "IronicRPG.RPGAI.StateTree.Strafe.MeleeContactHold",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPositioningContactHold::RunTest(const FString& Parameters)
{
	FStateTreeAIWorld F(true, true);
	AAIController* Controller = F.World->SpawnActor<AAIController>(F.SpawnParameters);
	AAIController* AttackerController = F.World->SpawnActor<AAIController>(F.SpawnParameters);
	ACharacter* Defender = F.World->SpawnActor<ACharacter>(FVector(120, 0, 100), FRotator::ZeroRotator, F.SpawnParameters);
	ACharacter* Attacker = F.World->SpawnActor<ACharacter>(FVector(0, 0, 100), FRotator::ZeroRotator, F.SpawnParameters);
	ACharacter* FocusTarget = F.World->SpawnActor<ACharacter>(FVector(390, 100, 100), FRotator::ZeroRotator, F.SpawnParameters);
	Controller->Possess(Defender);
	AttackerController->Possess(Attacker);
	Defender->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
	UStateTree* Tree = MakeStrafeTree(*this, FocusTarget);
	if (!Tree) { return false; }
	FInstancedPropertyBag Params = Tree->GetDefaultParameters();
	Params.SetValueObject(TEXT("Target"), FocusTarget);
	FStateTreeInstanceData Instance;
	FStateTreeExecutionContext Context(*Controller, *Tree, Instance);
	Context.SetContextDataByName(TEXT("AIController"), FStateTreeDataView(Controller));
	Context.SetContextDataByName(TEXT("Actor"), FStateTreeDataView(Defender));
	Context.Start(Params.GetValue());
	FStateTreeStrafeAroundPlayerInstanceData* Data = nullptr;
	for (int32 Index = 0; Index < Instance.Num(); ++Index)
	{
		if (!Instance.IsObject(Index) && Instance.GetMutableStruct(Index).GetScriptStruct() == FStateTreeStrafeAroundPlayerInstanceData::StaticStruct())
		{
			Data = Instance.GetMutableStruct(Index).GetPtr<FStateTreeStrafeAroundPlayerInstanceData>();
		}
	}
	if (!TestNotNull(TEXT("Positioning instance is available"), Data)) { Context.Stop(); return false; }
	UStrafeSlotSubsystem* Slots = F.World->GetSubsystem<UStrafeSlotSubsystem>();
	Data->SlotIndex = 0;
	Data->SourceSlot = 1;
	Slots->Reserve(FocusTarget, Defender, 0, FVector(700, 100, 100), 62);
	Slots->Reserve(FocusTarget, Defender, 1, Defender->GetActorLocation(), 62);
	TestFalse(TEXT("A transitional source claim initially excludes a short-range attacker"),
		Slots->Reserve(Defender, Attacker, 0, Attacker->GetActorLocation(), 62));
	UMeleeContactSubsystem* Contacts = F.World->GetSubsystem<UMeleeContactSubsystem>();
	const FGuid Handle = Contacts->Begin(Attacker, Defender, 120);
	Contacts->Refresh(Handle, true);
	TestEqual(TEXT("Contact keeps the positioning action alive"), Context.Tick(0.01f), EStateTreeRunStatus::Running);
	TestTrue(TEXT("The production positioning task observes incoming melee pressure"), Data->bMeleeContactActive);
	TestTrue(TEXT("Contact prevents ordinary strafe from reopening the gap"), Data->bMeleeContactHolding);
	TestEqual(TEXT("Incoming pressure does not replace the defender's own engagement focus"), Controller->GetFocusActor(), static_cast<AActor*>(FocusTarget));
	TestEqual(TEXT("Held destination remains at the defender"), Data->Destination, Defender->GetActorLocation());
	TestNull(TEXT("Holding owns no old movement request"), Data->MoveTask.Get());
	TestEqual(TEXT("Contact releases the transitional source claim"), Data->SourceSlot, INDEX_NONE);
	TestTrue(TEXT("Contact permits a physically valid short-range attack slot"),
		Slots->Reserve(Defender, Attacker, 0, Attacker->GetActorLocation(), 62));
	TestEqual(TEXT("Resting spacing remains unchanged"), Data->MinTargetDistance, 220.0f);
	Contacts->End(Handle);
	F.World->Tick(LEVELTICK_TimeOnly, 0.4f);
	Context.Tick(0.2f);
	TestFalse(TEXT("Ending contact restores ordinary positioning"), Data->bMeleeContactActive);
	TestEqual(TEXT("Spacing is restored at a slower recovery speed"), Defender->GetCharacterMovement()->MaxWalkSpeed, 120.0f);
	Data->MeleeContact.bEnabled = false;
	Context.Tick(0.2f);
	TestEqual(TEXT("Disabling coordination restores ordinary strafe speed"), Defender->GetCharacterMovement()->MaxWalkSpeed, 180.0f);
	Context.Stop();
	return true;
}
#endif
