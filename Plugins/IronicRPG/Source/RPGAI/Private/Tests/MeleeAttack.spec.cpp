// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Tests/MeleeAttackTestTypes.h"
#include "AIController.h"
#include "Controllers/RPGAIController.h"
#include "Characters/Components/CombatComponent.h"
#include "StateTree/StateTreeMeleeAttackTask.h"
#include "StateTree/StateTreeGetEngagementTargetTask.h"
#include "StateTree/StateTreeStrafeAroundPlayerTask.h"
#include "StateTree/StrafeSlotSubsystem.h"
#include "StateTree/MeleeContactSubsystem.h"
#include "Components/StateTreeAIComponentSchema.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Components/BoxComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "StateTree.h"
#include "StateTreeEditorData.h"
#include "StateTreeCompiler.h"
#include "StateTreeCompilerLog.h"
#include "StateTreeExecutionContext.h"
#include "UObject/UnrealType.h"

namespace
{
	const FRPGId TestAbilityId(FName(TEXT("TestMelee")));
	struct FMeleeWorld
	{
		UWorld* World = nullptr;
		AAIController* Controller = nullptr;
		ACharacter* Pawn = nullptr;
		AActor* Target = nullptr;
		UMeleeAttackTestASC* ASC = nullptr;
		FGameplayAbilitySpecHandle Handle;
		UMeleeAttackTestAbility* Ability = nullptr;
		FMeleeWorld(bool bNavigation = false, bool bRPGController = false)
		{
			const UWorld::InitializationValues Values = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(true)
				.CreateNavigation(bNavigation).CreateAISystem(true).ShouldSimulatePhysics(false).CreateFXSystem(false);
			World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
			GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
			FActorSpawnParameters Spawn;
			Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			Controller = bRPGController ? static_cast<AAIController*>(World->SpawnActor<ARPGAIController>(Spawn)) : World->SpawnActor<AAIController>(Spawn);
			Pawn = World->SpawnActor<ACharacter>(FVector(200, 0, 100), FRotator(0, 180, 0), Spawn);
			Target = World->SpawnActor<AActor>(Spawn);
			USceneComponent* Root = NewObject<USceneComponent>(Target);
			Target->SetRootComponent(Root);
			Root->RegisterComponent();
			Target->SetActorLocation(FVector(0, 0, 100));
			for (AActor* Actor : { static_cast<AActor*>(Pawn), Target })
			{
				UCombatComponent* Combat = NewObject<UCombatComponent>(Actor);
				Actor->AddInstanceComponent(Combat);
				Combat->RegisterComponent();
			}
			Controller->Possess(Pawn);
			if (ARPGAIController* RPGController = Cast<ARPGAIController>(Controller)) { RPGController->CurrentEngagementTarget = Target; }
			Pawn->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
			Pawn->GetCharacterMovement()->MaxWalkSpeed = 500;
			ASC = NewObject<UMeleeAttackTestASC>(Pawn);
			Pawn->AddInstanceComponent(ASC);
			ASC->RegisterComponent();
			ASC->InitAbilityActorInfo(Pawn, Pawn);
			Handle = ASC->GrantTestAbility(TestAbilityId);
			Ability = Cast<UMeleeAttackTestAbility>(ASC->FindAbilitySpecFromHandle(Handle)->GetPrimaryInstance());
		}
		~FMeleeWorld()
		{
			World->DestroyWorld(false);
			GEngine->DestroyWorldContext(World);
		}
	};

	UStateTree* MakeMeleeTree(FAutomationTestBase& Test, bool bReadyCondition = false, float Range = 220)
	{
		UStateTree* Tree = NewObject<UStateTree>();
		UStateTreeEditorData* Editor = NewObject<UStateTreeEditorData>(Tree);
		Tree->EditorData = Editor;
		Editor->Schema = NewObject<UStateTreeAIComponentSchema>(Editor);
		UStateTreeState& Root = Editor->AddSubTree(TEXT("Melee"));
		auto& Task = Root.AddTask<FStateTreeMeleeAttackTask>();
		Task.GetInstanceData().AbilityId = TestAbilityId;
		Task.GetInstanceData().AttackRange = Range;
		FStructProperty* ParamProperty = FindFProperty<FStructProperty>(UStateTreeEditorData::StaticClass(), TEXT("RootParameterPropertyBag"));
		ParamProperty->ContainerPtrToValuePtr<FInstancedPropertyBag>(Editor)->AddProperty(TEXT("Target"), EPropertyBagPropertyType::Object,
			AActor::StaticClass());
		Editor->AddPropertyBinding(FPropertyBindingPath(Editor->GetRootParametersGuid(), TEXT("Target")),
			FPropertyBindingPath(Task.ID, TEXT("TargetActor")));
		FGuid ConditionID;
		if (bReadyCondition)
		{
			auto& Ready = Root.AddEnterCondition<FStateTreeMeleeAbilityReadyCondition>();
			Ready.GetInstanceData().AbilityId = TestAbilityId;
			ConditionID = Ready.ID;
		}
		for (const FStateTreeExternalDataDesc& Desc : Editor->Schema->GetContextDataDescs())
		{
			if (Desc.Name == TEXT("AIController"))
			{
				Editor->AddPropertyBinding(FPropertyBindingPath(Desc.ID), FPropertyBindingPath(Task.ID, TEXT("AIController")));
				if (ConditionID.IsValid())
				{
					Editor->AddPropertyBinding(FPropertyBindingPath(Desc.ID), FPropertyBindingPath(ConditionID, TEXT("AIController")));
				}
			}
		}
		if (ConditionID.IsValid())
		{
			Editor->AddPropertyBinding(FPropertyBindingPath(Editor->GetRootParametersGuid(), TEXT("Target")),
				FPropertyBindingPath(ConditionID, TEXT("TargetActor")));
		}
		Root.AddTransition(EStateTreeTransitionTrigger::OnStateSucceeded, EStateTreeTransitionType::Succeeded);
		Root.AddTransition(EStateTreeTransitionTrigger::OnStateFailed, EStateTreeTransitionType::Failed);
		FStateTreeCompilerLog Log;
		FStateTreeCompiler Compiler(Log);
		if (!Compiler.Compile(*Tree)) { Log.DumpToLog(LogTemp); Test.AddError(TEXT("Melee task/condition failed AI-schema compilation")); return nullptr; }
		return Tree;
	}

	struct FMeleeRun
	{
		FStateTreeInstanceData Instance;
		FStateTreeExecutionContext Context;
		FInstancedPropertyBag Params;
		FMeleeRun(FMeleeWorld& World, UStateTree& Tree) : Context(*World.Controller, Tree, Instance), Params(Tree.GetDefaultParameters())
		{
			Params.SetValueObject(TEXT("Target"), World.Target);
			Context.SetContextDataByName(TEXT("AIController"), FStateTreeDataView(World.Controller));
			Context.SetContextDataByName(TEXT("Actor"), FStateTreeDataView(World.Pawn));
		}
		~FMeleeRun() { Context.Stop(); }
		EStateTreeRunStatus Start() { return Context.Start(Params.GetValue()); }
		FStateTreeMeleeAttackInstanceData* Data()
		{
			for (int32 Index = 0; Index < Instance.Num(); ++Index)
			{
				if (!Instance.IsObject(Index) && Instance.GetMutableStruct(Index).GetScriptStruct() == FStateTreeMeleeAttackInstanceData::StaticStruct())
				{
					return Instance.GetMutableStruct(Index).GetPtr<FStateTreeMeleeAttackInstanceData>();
				}
			}
			return nullptr;
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeleeHitRecovery, "IronicRPG.RPGAI.StateTree.Melee.HitRecoveryPositioning",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMeleeHitRecovery::RunTest(const FString& Parameters)
{
	FMeleeWorld World(true, true);
	UStateTree* Tree = NewObject<UStateTree>();
	UStateTreeEditorData* Editor = NewObject<UStateTreeEditorData>(Tree);
	Tree->EditorData = Editor;
	Editor->Schema = NewObject<UStateTreeAIComponentSchema>(Editor);
	UStateTreeState& Root = Editor->AddSubTree(TEXT("Combat"));
	UStateTreeState& Attack = Root.AddChildState(TEXT("Attack"));
	UStateTreeState& Position = Root.AddChildState(TEXT("Strafe"));
	auto& AttackTask = Attack.AddTask<FStateTreeMeleeAttackTask>();
	AttackTask.GetInstanceData().AbilityId = TestAbilityId;
	auto& PositionTask = Position.AddTask<FStateTreeStrafeAroundPlayerTask>();
	FStructProperty* ParamProperty = FindFProperty<FStructProperty>(UStateTreeEditorData::StaticClass(), TEXT("RootParameterPropertyBag"));
	ParamProperty->ContainerPtrToValuePtr<FInstancedPropertyBag>(Editor)->AddProperty(TEXT("Target"), EPropertyBagPropertyType::Object,
		AActor::StaticClass());
	for (FGuid TaskID : { AttackTask.ID, PositionTask.ID })
	{
		Editor->AddPropertyBinding(FPropertyBindingPath(Editor->GetRootParametersGuid(), TEXT("Target")),
			FPropertyBindingPath(TaskID, TEXT("TargetActor")));
		for (const FStateTreeExternalDataDesc& Desc : Editor->Schema->GetContextDataDescs())
		{
			if (Desc.Name == TEXT("AIController"))
			{
				Editor->AddPropertyBinding(FPropertyBindingPath(Desc.ID), FPropertyBindingPath(TaskID, TEXT("AIController")));
			}
		}
	}
	Attack.AddTransition(EStateTreeTransitionTrigger::OnStateFailed, EStateTreeTransitionType::GotoState, &Position);
	Position.AddTransition(EStateTreeTransitionTrigger::OnStateFailed, EStateTreeTransitionType::Failed);
	FStateTreeCompilerLog Log;
	FStateTreeCompiler Compiler(Log);
	if (!Compiler.Compile(*Tree)) { Log.DumpToLog(LogTemp); AddError(TEXT("Hit recovery tree failed compilation")); return false; }
	FMeleeRun Run(World, *Tree);
	Run.Start();
	if (!TestTrue(TEXT("The attack is active before being hit"), World.Ability->IsActive())) { return false; }
	World.Ability->Finish(true);
	World.Pawn->GetCharacterMovement()->SetMovementMode(MOVE_None);
	TestEqual(TEXT("Cancelled attack returns to positioning during the hit reaction"), Run.Context.Tick(0.1f), EStateTreeRunStatus::Running);
	World.Pawn->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
	TestEqual(TEXT("Ending the hit reaction keeps the positioning action running"), Run.Context.Tick(0.1f), EStateTreeRunStatus::Running);
	TestEqual(TEXT("The recovered action applies strafe speed"), World.Pawn->GetCharacterMovement()->MaxWalkSpeed, 180.0f);
	TestEqual(TEXT("The cancelled attack is not retried automatically"), World.Ability->ActivationCount, 1);
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeleeSavedCompletion, "IronicRPG.RPGAI.StateTree.Melee.SavedCompletionWithTargetTask",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMeleeSavedCompletion::RunTest(const FString& Parameters)
{
	UStateTree* Saved = LoadObject<UStateTree>(nullptr, TEXT("/Game/Characters/Enemies/AI/ST_Enemy.ST_Enemy"));
	if (!TestNotNull(TEXT("Saved enemy tree loads"), Saved)) { return false; }
	UStateTreeState* SavedMelee = nullptr;
	TFunction<void(UStateTreeState*)> Walk = [&](UStateTreeState* State)
	{
		if (State->Name == TEXT("Melee")) { SavedMelee = State; }
		for (UStateTreeState* Child : State->Children) { Walk(Child); }
	};
	for (UStateTreeState* Root : CastChecked<UStateTreeEditorData>(Saved->EditorData)->SubTrees) { Walk(Root); }
	if (!TestNotNull(TEXT("Saved Melee state exists"), SavedMelee)) { return false; }
	const FStateTreeEditorNode* SavedAction = SavedMelee->Tasks.FindByPredicate([](const FStateTreeEditorNode& Task)
	{
		return Task.Node.GetScriptStruct() == FStateTreeMeleeAttackTask::StaticStruct();
	});
	if (!TestNotNull(TEXT("Saved Melee action exists"), SavedAction)) { return false; }
	for (bool bCancelled : { false, true })
	{
		FMeleeWorld World(false, true);
		UStateTree* Tree = MakeMeleeTree(*this);
		if (!Tree) { return false; }
		UStateTreeEditorData* Editor = CastChecked<UStateTreeEditorData>(Tree->EditorData);
		UStateTreeState* Root = Editor->SubTrees[0];
		Root->TasksCompletion = SavedMelee->TasksCompletion;
		Root->Tasks[0].Node = SavedAction->Node;
		auto& TargetTask = Root->AddTask<FStateTreeGetEngagementTargetTask>();
		for (const FStateTreeExternalDataDesc& Desc : Editor->Schema->GetContextDataDescs())
		{
			if (Desc.Name == TEXT("AIController"))
			{
				Editor->AddPropertyBinding(FPropertyBindingPath(Desc.ID), FPropertyBindingPath(TargetTask.ID, TEXT("AIController")));
			}
		}
		FStateTreeCompilerLog Log;
		FStateTreeCompiler Compiler(Log);
		if (!Compiler.Compile(*Tree)) { Log.DumpToLog(LogTemp); return false; }
		FMeleeRun Run(World, *Tree);
		Run.Start();
		if (!TestTrue(TEXT("Attack starts with the saved task completion settings"), World.Ability->IsActive())) { return false; }
		World.Ability->Finish(bCancelled);
		TestEqual(TEXT("An ongoing target task does not swallow attack completion"), Run.Context.Tick(0.1f),
			bCancelled ? EStateTreeRunStatus::Failed : EStateTreeRunStatus::Succeeded);
	}
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeleeAIEligibility, "IronicRPG.RPGAI.StateTree.Melee.AIEligibility",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMeleeAIEligibility::RunTest(const FString& Parameters)
{
	FMeleeWorld World;
	FAbilityData Data;
	if (!TestTrue(TEXT("The learned ability is available"), World.ASC->FindAbilityDataById(TestAbilityId, Data))) { return false; }
	auto* Asset = const_cast<UAbilityAsset*>(Data.AbilityAsset.Get());
	FindFProperty<FBoolProperty>(UAbilityAsset::StaticClass(), TEXT("bCanBeUsedByAI"))->SetPropertyValue_InContainer(Asset, false);
	UStateTree* Tree = MakeMeleeTree(*this);
	if (!Tree) { return false; }
	FMeleeRun Run(World, *Tree);
	Run.Start();
	TestEqual(TEXT("An AI-ineligible ability is never activated by the compiled task"), World.Ability->ActivationCount, 0);
	TestEqual(TEXT("The rejected action finishes as failure"), Run.Context.Tick(0.1f), EStateTreeRunStatus::Failed);
	TestTrue(TEXT("The same ability still supports explicit activation"), World.ASC->TryActivateAbilityById(TestAbilityId));
	World.Ability->Finish();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeleeCompletion, "IronicRPG.RPGAI.StateTree.Melee.Completion",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMeleeCompletion::RunTest(const FString& Parameters)
{
	FMeleeWorld World;
	UStateTree* Tree = MakeMeleeTree(*this, true);
	if (!Tree || !TestNotNull(TEXT("The GAS primary instance exists"), World.Ability)) { return false; }
	FMeleeRun Run(World, *Tree);
	TestEqual(TEXT("Activation waits for the ability"), Run.Start(), EStateTreeRunStatus::Running);
	TestEqual(TEXT("The configured ability activates exactly once"), World.Ability->ActivationCount, 1);
	TestEqual(TEXT("Approach speed is restored before casting"), World.Pawn->GetCharacterMovement()->MaxWalkSpeed, 500.0f);
	const FRPGId OtherId(FName(TEXT("OtherMelee")));
	const FGameplayAbilitySpecHandle OtherHandle = World.ASC->GrantTestAbility(OtherId);
	World.ASC->TryActivateAbilityById(OtherId, false);
	Cast<UMeleeAttackTestAbility>(World.ASC->FindAbilitySpecFromHandle(OtherHandle)->GetPrimaryInstance())->Finish();
	World.Pawn->GetCharacterMovement()->SetMovementMode(MOVE_None);
	TestEqual(TEXT("Unrelated end and casting movement lock do not end this action"), Run.Context.Tick(0.2f), EStateTreeRunStatus::Running);
	World.Ability->Finish();
	TestEqual(TEXT("Only the owned normal end succeeds"), Run.Context.Tick(0.2f), EStateTreeRunStatus::Succeeded);
	TestFalse(TEXT("Completion removes ability-ended subscriptions"), World.ASC->OnAbilityEnded.IsBound());
	TestFalse(TEXT("Completion removes activation subscriptions"), World.ASC->AbilityActivatedCallbacks.IsBound());
	APawn* Other = World.World->SpawnActor<APawn>();
	TestTrue(TEXT("Completion releases its slot"),
		World.World->GetSubsystem<UStrafeSlotSubsystem>()->Reserve(World.Target, Other, 0, FVector(200, 0, 100), 62));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeleeSynchronousEnd, "IronicRPG.RPGAI.StateTree.Melee.SynchronousEnd",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMeleeSynchronousEnd::RunTest(const FString& Parameters)
{
	for (bool bCancel : { false, true })
	{
		FMeleeWorld World;
		UStateTree* Tree = MakeMeleeTree(*this);
		if (!Tree || !World.Ability) { return false; }
		World.Ability->bFinishImmediately = true;
		World.Ability->bCancelImmediately = bCancel;
		FMeleeRun Run(World, *Tree);
		Run.Start();
		TestEqual(TEXT("An immediate end is observed during activation and settled on the transition tick"), Run.Context.Tick(0.0f),
			bCancel ? EStateTreeRunStatus::Failed : EStateTreeRunStatus::Succeeded);
		TestFalse(TEXT("Immediate end cleans subscriptions"), World.ASC->OnAbilityEnded.IsBound());
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeleeInterruptions, "IronicRPG.RPGAI.StateTree.Melee.Interruptions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMeleeInterruptions::RunTest(const FString& Parameters)
{
	for (int32 Case = 0; Case < 7; ++Case)
	{
		FMeleeWorld World;
		UStateTree* Tree = MakeMeleeTree(*this);
		if (!Tree || !World.Ability) { return false; }
		FMeleeRun Run(World, *Tree);
		TestEqual(TEXT("Attack starts before interruption"), Run.Start(), EStateTreeRunStatus::Running);
		FStateTreeMeleeAttackInstanceData* Data = Run.Data();
		if (!TestNotNull(TEXT("The attack instance is retained"), Data)) { return false; }
		if (Case == 0) { World.Ability->Finish(true); }
		if (Case == 1) { World.Target->Destroy(); }
		if (Case == 2) { World.Controller->UnPossess(); }
		if (Case == 3) { Data->ExecutionTimeout = 0.1f; }
		if (Case == 4) { Run.Context.Stop(); }
		if (Case == 5)
		{
			World.ASC->InitAbilityActorInfo(World.Pawn, World.Target);
		}
		if (Case == 6) { World.ASC->AddLooseGameplayTag(FGameplayTag::RequestGameplayTag(TEXT("Character.State.Dead"))); }
		if (Case != 4) { TestEqual(TEXT("Invalidation fails the owned action"), Run.Context.Tick(0.2f), EStateTreeRunStatus::Failed); }
		TestFalse(TEXT("Exit cancels only its active ability"), World.Ability->IsActive());
		TestFalse(TEXT("Every interruption removes subscriptions"), World.ASC->OnAbilityEnded.IsBound());
		TestEqual(TEXT("Every interruption restores approach speed"), World.Pawn->GetCharacterMovement()->MaxWalkSpeed, 500.0f);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeleeApproach, "IronicRPG.RPGAI.StateTree.Melee.ApproachAndValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMeleeApproach::RunTest(const FString& Parameters)
{
	{
		FMeleeWorld World(true);
		World.Pawn->SetActorLocation(FVector(600, 0, 100));
		UStateTree* Tree = MakeMeleeTree(*this);
		if (!Tree) { return false; }
		FMeleeRun Run(World, *Tree);
		TestEqual(TEXT("No generated mesh waits rather than rushing to the common center"), Run.Start(), EStateTreeRunStatus::Running);
		FStateTreeMeleeAttackInstanceData* Data = Run.Data();
		if (!Data) { return false; }
		TestEqual(TEXT("Approach does not activate at a distance"), World.Ability->ActivationCount, 0);
		Data->ApproachTimeout = 0.1f;
		TestEqual(TEXT("An unreachable approach has a bounded timeout"), Run.Context.Tick(0.2f), EStateTreeRunStatus::Failed);
		TestEqual(TEXT("The timeout is distinguishable from target loss"), Data->FailureReason, EMeleeAttackFailure::ApproachTimeout);
	}
	{
		FMeleeWorld World;
		UStateTree* Tree = MakeMeleeTree(*this, false, 10);
		if (!Tree) { return false; }
		FMeleeRun Run(World, *Tree);
		Run.Start();
		TestEqual(TEXT("An impossible capsule range is rejected"), Run.Context.Tick(0.0f), EStateTreeRunStatus::Failed);
		TestEqual(TEXT("Invalid settings never activate GAS"), World.Ability->ActivationCount, 0);
	}
	{
		FMeleeWorld World;
		World.ASC->TryActivateAbilityById(TestAbilityId, false);
		UStateTree* Tree = MakeMeleeTree(*this);
		if (!Tree) { return false; }
		FMeleeRun Run(World, *Tree);
		Run.Start();
		TestEqual(TEXT("An already active ability cannot be claimed by the task"), Run.Context.Tick(0.0f), EStateTreeRunStatus::Failed);
		TestTrue(TEXT("Unowned activation is not cancelled"), World.Ability->IsActive());
		World.Ability->Finish();
	}
	{
		FMeleeWorld World(true);
		World.Pawn->SetActorLocation(FVector(600, 0, 100));
		UStateTree* Tree = MakeMeleeTree(*this);
		if (!Tree) { return false; }
		FMeleeRun Run(World, *Tree);
		Run.Start();
		World.Pawn->GetCharacterMovement()->SetMovementMode(MOVE_None);
		TestEqual(TEXT("A movement lock pauses approach without activating"), Run.Context.Tick(0.2f), EStateTreeRunStatus::Running);
		World.Pawn->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
		World.Pawn->SetActorLocation(FVector(200, 0, 100));
		Run.Context.Tick(0.2f);
		TestEqual(TEXT("Entering range transitions the existing action to Execute"), World.Ability->ActivationCount, 1);
		World.Ability->Finish();
		TestEqual(TEXT("Approach then normal execution can complete"), Run.Context.Tick(0.2f), EStateTreeRunStatus::Succeeded);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeleeFacingAndLine, "IronicRPG.RPGAI.StateTree.Melee.FacingAndLine",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMeleeFacingAndLine::RunTest(const FString& Parameters)
{
	{
		FMeleeWorld World;
		World.Pawn->SetActorRotation(FRotator::ZeroRotator);
		UStateTree* Tree = MakeMeleeTree(*this);
		if (!Tree) { return false; }
		FMeleeRun Run(World, *Tree);
		TestEqual(TEXT("A close actor waits to face the target"), Run.Start(), EStateTreeRunStatus::Running);
		TestEqual(TEXT("Facing away never activates the attack"), World.Ability->ActivationCount, 0);
		World.Pawn->SetActorRotation(FRotator(0, 180, 0));
		Run.Context.Tick(0.2f);
		TestEqual(TEXT("Facing the target allows one activation"), World.Ability->ActivationCount, 1);
	}
	{
		FMeleeWorld World(true);
		AActor* Wall = World.World->SpawnActor<AActor>();
		UBoxComponent* Box = NewObject<UBoxComponent>(Wall);
		Wall->SetRootComponent(Box);
		Box->SetBoxExtent(FVector(10, 100, 100));
		Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		Box->SetCollisionResponseToAllChannels(ECR_Block);
		Box->RegisterComponent();
		Wall->SetActorLocation(FVector(100, 0, 100));
		UStateTree* Tree = MakeMeleeTree(*this);
		if (!Tree) { return false; }
		FMeleeRun Run(World, *Tree);
		Run.Start();
		TestEqual(TEXT("A wall blocks GAS activation even inside range"), World.Ability->ActivationCount, 0);
	}
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeleeTargetSelection, "IronicRPG.RPGAI.StateTree.Melee.TargetSelection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMeleeTargetSelection::RunTest(const FString& Parameters)
{
	for (bool bNewTarget : { false, true })
	{
		FMeleeWorld World(false, true);
		UStateTree* Tree = MakeMeleeTree(*this);
		if (!Tree) { return false; }
		FMeleeRun Run(World, *Tree);
		TestEqual(TEXT("The visible selected target can be attacked"), Run.Start(), EStateTreeRunStatus::Running);
		FStateTreeMeleeAttackInstanceData* Data = Run.Data();
		if (!Data) { return false; }
		Cast<ARPGAIController>(World.Controller)->CurrentEngagementTarget = bNewTarget ? World.Pawn : nullptr;
		TestEqual(TEXT("Changing sight selection interrupts the attack immediately"), Run.Context.Tick(0.2f), EStateTreeRunStatus::Failed);
		TestEqual(TEXT("Target loss and replacement have different outcomes"), Data->FailureReason,
			bNewTarget ? EMeleeAttackFailure::TargetChanged : EMeleeAttackFailure::NoTarget);
		TestFalse(TEXT("Target invalidation cancels the owned activation"), World.Ability->IsActive());
	}
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeleeAvailability, "IronicRPG.RPGAI.StateTree.Melee.Availability",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMeleeAvailability::RunTest(const FString& Parameters)
{
	for (bool bCondition : { false, true })
	{
		FMeleeWorld World;
		World.Ability->bAvailabilityAllowed = false;
		UStateTree* Tree = MakeMeleeTree(*this, bCondition);
		if (!Tree) { return false; }
		FMeleeRun Run(World, *Tree);
		if (bCondition)
		{
			AddExpectedError(TEXT("FStateTreeExecutionContext::Start: Failed to select initial state"), EAutomationExpectedErrorFlags::Contains, 1);
		}
		const EStateTreeRunStatus Start = Run.Start();
		TestEqual(TEXT("Instance availability, rather than CDO defaults, prevents attack"),
			Start == EStateTreeRunStatus::Running ? Run.Context.Tick(0.0f) : Start, EStateTreeRunStatus::Failed);
		TestEqual(TEXT("Availability queries never consume or activate the skill"), World.Ability->ActivationCount, 0);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeleeTokens, "IronicRPG.RPGAI.StateTree.Melee.AttackTokens",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMeleeTokens::RunTest(const FString& Parameters)
{
	FMeleeWorld World;
	AActor* Other = World.World->SpawnActor<AActor>();
	UCombatComponent* OtherCombat = NewObject<UCombatComponent>(Other);
	Other->AddInstanceComponent(OtherCombat);
	OtherCombat->RegisterComponent();
	UCombatComponent* Pool = World.Target->FindComponentByClass<UCombatComponent>();
	FAttackTokenHandle OtherPermit;
	TestTrue(TEXT("Another AI consumes the shared target capacity"), OtherCombat->TryAcquireAttackTokens(World.Target, 1, OtherPermit));
	UStateTree* Tree = MakeMeleeTree(*this);
	if (!Tree) { return false; }
	{
		FMeleeRun Run(World, *Tree);
		Run.Start();
		TestEqual(TEXT("A stale preview cannot overbook the target"), Run.Context.Tick(0.0f), EStateTreeRunStatus::Failed);
		TestEqual(TEXT("Token denial is distinct from a lost target"), Run.Data()->FailureReason, EMeleeAttackFailure::TokenUnavailable);
		TestEqual(TEXT("Denial never starts GAS"), World.Ability->ActivationCount, 0);
	}
	TestTrue(TEXT("The other holder returns its allocation"), OtherCombat->ReleaseAttackTokens(OtherPermit));
	{
		FMeleeRun Run(World, *Tree);
		TestEqual(TEXT("A freed allocation allows the attack"), Run.Start(), EStateTreeRunStatus::Running);
		TestEqual(TEXT("Executing GAS holds the target capacity"), Pool->GetAvailableCombatTokens(), 0);
		World.Ability->Finish();
		TestEqual(TEXT("GAS end returns capacity before the next ST tick"), Pool->GetAvailableCombatTokens(), 1);
		TestEqual(TEXT("Normal completion still succeeds"), Run.Context.Tick(0.1f), EStateTreeRunStatus::Succeeded);
	}
	World.ASC->bRejectActivation = true;
	{
		FMeleeRun Run(World, *Tree);
		Run.Start();
		TestEqual(TEXT("An activation failure fails the action"), Run.Context.Tick(0.0f), EStateTreeRunStatus::Failed);
		TestEqual(TEXT("Activation failure immediately returns the prepared allocation"), Pool->GetAvailableCombatTokens(), 1);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeleeApproachToken, "IronicRPG.RPGAI.StateTree.Melee.ApproachToken",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMeleeApproachToken::RunTest(const FString& Parameters)
{
	FMeleeWorld World;
	UStateTree* Tree = MakeMeleeTree(*this);
	if (!Tree) { return false; }
	UCombatComponent* Pool = World.Target->FindComponentByClass<UCombatComponent>();
	AActor* Other = World.World->SpawnActor<AActor>();
	UCombatComponent* OtherCombat = NewObject<UCombatComponent>(Other);
	Other->AddInstanceComponent(OtherCombat);
	OtherCombat->RegisterComponent();
	World.Pawn->GetCharacterMovement()->SetMovementMode(MOVE_None);
	{
		FMeleeRun Run(World, *Tree);
		TestEqual(TEXT("Melee enters approach while movement is locked"), Run.Start(), EStateTreeRunStatus::Running);
		TestEqual(TEXT("No ability has started during approach"), World.Ability->ActivationCount, 0);
		TestEqual(TEXT("Entry reserves capacity before approaching or facing"), Pool->GetAvailableCombatTokens(), 0);
		FAttackTokenHandle OtherPermit;
		TestFalse(TEXT("Another AI cannot preview entry while the first is approaching"), OtherCombat->CanAcquireAttackTokens(World.Target, 1));
		TestFalse(TEXT("Another AI cannot reserve the same approach capacity"), OtherCombat->TryAcquireAttackTokens(World.Target, 1, OtherPermit));
		Run.Context.Stop();
		TestEqual(TEXT("Leaving before activation returns the reservation"), Pool->GetAvailableCombatTokens(), 1);
	}
	{
		FMeleeRun Run(World, *Tree);
		Run.Start();
		TestEqual(TEXT("Approach timeout fails"), Run.Context.Tick(6.1f), EStateTreeRunStatus::Failed);
		TestEqual(TEXT("Approach timeout returns the reservation"), Pool->GetAvailableCombatTokens(), 1);
	}
	{
		FMeleeRun Run(World, *Tree);
		Run.Start();
		World.Pawn->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
		Run.Context.Tick(0.2f);
		TestEqual(TEXT("The same entry reservation transfers to executing GAS"), World.Ability->ActivationCount, 1);
		TestEqual(TEXT("Activation does not acquire a second reservation"), Pool->GetAvailableCombatTokens(), 0);
		World.Ability->Finish();
		TestEqual(TEXT("Actual GAS end returns the entry reservation"), Pool->GetAvailableCombatTokens(), 1);
		TestEqual(TEXT("The action succeeds normally"), Run.Context.Tick(0.1f), EStateTreeRunStatus::Succeeded);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeleeNonCancelableToken, "IronicRPG.RPGAI.StateTree.Melee.NonCancelableToken",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMeleeNonCancelableToken::RunTest(const FString& Parameters)
{
	FMeleeWorld World;
	UStateTree* Tree = MakeMeleeTree(*this);
	if (!Tree) { return false; }
	FMeleeRun Run(World, *Tree);
	Run.Start();
	World.Ability->SetCanBeCanceled(false);
	Run.Context.Stop();
	TestTrue(TEXT("An uncancellable ability may outlive the ST action"), World.Ability->IsActive());
	UCombatComponent* Pool = World.Target->FindComponentByClass<UCombatComponent>();
	TestEqual(TEXT("Leaving ST cannot release an active ability's token"), Pool->GetAvailableCombatTokens(), 0);
	World.Ability->Finish();
	TestEqual(TEXT("The component's persistent subscription returns the token at actual end"), Pool->GetAvailableCombatTokens(), 1);
	TestFalse(TEXT("Persistent subscription is removed after actual end"), World.ASC->OnAbilityEnded.IsBound());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeleeTokenMetadata, "IronicRPG.RPGAI.StateTree.Melee.TokenMetadata",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMeleeTokenMetadata::RunTest(const FString& Parameters)
{
	FMeleeWorld World;
	UAbilityAsset* Asset = const_cast<UAbilityAsset*>(World.ASC->GetLearnedAbilities().FindChecked(TestAbilityId).AbilityAsset.Get());
	FIntProperty* Cost = FindFProperty<FIntProperty>(UAbilityAsset::StaticClass(), TEXT("AttackTokenCost"));
	FBoolProperty* Required = FindFProperty<FBoolProperty>(UAbilityAsset::StaticClass(), TEXT("bRequiresAttackToken"));
	if (!TestNotNull(TEXT("The ability owns its token cost"), Cost) || !TestNotNull(TEXT("The ability owns its bypass policy"), Required))
	{
		return false;
	}
	Cost->SetPropertyValue_InContainer(Asset, 2);
	UStateTree* Tree = MakeMeleeTree(*this, true);
	if (!Tree) { return false; }
	{
		FMeleeRun Run(World, *Tree);
		AddExpectedError(TEXT("Failed to select initial state"), EAutomationExpectedErrorFlags::Contains, 1);
		TestEqual(TEXT("The ready condition respects the asset's weighted request"), Run.Start(), EStateTreeRunStatus::Failed);
		TestEqual(TEXT("A rejected preview never activates GAS"), World.Ability->ActivationCount, 0);
		TestEqual(TEXT("A rejected preview does not reserve tokens"),
			World.Target->FindComponentByClass<UCombatComponent>()->GetAvailableCombatTokens(), 1);
	}
	Required->SetPropertyValue_InContainer(Asset, false);
	{
		FMeleeRun Run(World, *Tree);
		TestEqual(TEXT("An explicit skill bypass permits the action"), Run.Start(), EStateTreeRunStatus::Running);
		TestEqual(TEXT("A bypass never consumes the target pool"),
			World.Target->FindComponentByClass<UCombatComponent>()->GetAvailableCombatTokens(), 1);
		World.Ability->Finish();
		TestEqual(TEXT("Bypassed abilities retain normal completion"), Run.Context.Tick(0.1f), EStateTreeRunStatus::Succeeded);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeleeTokenWait, "IronicRPG.RPGAI.StateTree.Melee.TokenWaiting",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMeleeTokenWait::RunTest(const FString& Parameters)
{
	FMeleeWorld World(false, true);
	AActor* Other = World.World->SpawnActor<AActor>();
	UCombatComponent* OtherCombat = NewObject<UCombatComponent>(Other);
	Other->AddInstanceComponent(OtherCombat);
	OtherCombat->RegisterComponent();
	FAttackTokenHandle Held;
	OtherCombat->TryAcquireAttackTokens(World.Target, 1, Held);
	UScriptStruct* DelayType = FindObject<UScriptStruct>(nullptr, TEXT("/Script/StateTreeModule.StateTreeDelayTask"));
	if (!TestNotNull(TEXT("The native delay task is reflected"), DelayType)) { return false; }
	UStateTree* Tree = NewObject<UStateTree>();
	UStateTreeEditorData* Editor = NewObject<UStateTreeEditorData>(Tree);
	Tree->EditorData = Editor;
	Editor->Schema = NewObject<UStateTreeAIComponentSchema>(Editor);
	UStateTreeState& Root = Editor->AddSubTree(TEXT("Combat"));
	UStateTreeState& Chase = Root.AddChildState(TEXT("Chase"));
	UStateTreeState& Wait = Chase.AddChildState(TEXT("TryMelee"));
	UStateTreeState& Attack = Root.AddChildState(TEXT("Melee"));
	FStateTreeEditorNode& Delay = Wait.Tasks.AddDefaulted_GetRef();
	Delay.InitializeAs(&Wait, DelayType);
	FindFProperty<FFloatProperty>(Delay.Instance.GetScriptStruct(), TEXT("Duration"))->SetPropertyValue_InContainer(
		Delay.Instance.GetMutableMemory(), 0.05f);
	auto& AttackTask = Attack.AddTask<FStateTreeMeleeAttackTask>();
	AttackTask.GetInstanceData().AbilityId = TestAbilityId;
	FStateTreeTransition& Attempt = Wait.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, &Attack);
	auto& Preview = Attempt.AddConditionWithOuter<FStateTreeAttackTokenAvailableCondition>(&Wait);
	Preview.GetInstanceData().AbilityId = TestAbilityId;
	FStateTreeTransition& Retry = Wait.AddTransition(EStateTreeTransitionTrigger::OnStateCompleted, EStateTreeTransitionType::GotoState, &Wait);
	Retry.Priority = EStateTreeTransitionPriority::Low;
	Attack.AddTransition(EStateTreeTransitionTrigger::OnStateSucceeded, EStateTreeTransitionType::Succeeded);
	Attack.AddTransition(EStateTreeTransitionTrigger::OnStateFailed, EStateTreeTransitionType::Failed);
	FStructProperty* ParamProperty = FindFProperty<FStructProperty>(UStateTreeEditorData::StaticClass(), TEXT("RootParameterPropertyBag"));
	ParamProperty->ContainerPtrToValuePtr<FInstancedPropertyBag>(Editor)->AddProperty(TEXT("Target"), EPropertyBagPropertyType::Object,
		AActor::StaticClass());
	Editor->AddPropertyBinding(FPropertyBindingPath(Editor->GetRootParametersGuid(), TEXT("Target")),
		FPropertyBindingPath(AttackTask.ID, TEXT("TargetActor")));
	for (const FStateTreeExternalDataDesc& Desc : Editor->Schema->GetContextDataDescs())
	{
		if (Desc.Name == TEXT("AIController"))
		{
			Editor->AddPropertyBinding(FPropertyBindingPath(Desc.ID), FPropertyBindingPath(AttackTask.ID, TEXT("AIController")));
			Editor->AddPropertyBinding(FPropertyBindingPath(Desc.ID), FPropertyBindingPath(Preview.ID, TEXT("AIController")));
		}
	}
	FStateTreeCompilerLog Log;
	FStateTreeCompiler Compiler(Log);
	if (!Compiler.Compile(*Tree)) { Log.DumpToLog(LogTemp); return false; }
	FMeleeRun Run(World, *Tree);
	TestEqual(TEXT("Waiting starts while another AI owns capacity"), Run.Start(), EStateTreeRunStatus::Running);
	for (int32 Index = 0; Index < 10; ++Index)
	{
		TestEqual(TEXT("A completed delay can retry without leaving combat"), Run.Context.Tick(0.1f), EStateTreeRunStatus::Running);
	}
	TestEqual(TEXT("Waiting does not activate the skill"), World.Ability->ActivationCount, 0);
	OtherCombat->ReleaseAttackTokens(Held);
	Run.Context.Tick(0.1f);
	TestEqual(TEXT("A later retry notices released capacity"), World.Ability->ActivationCount, 1);
	World.Ability->Finish();
	TestEqual(TEXT("The selected attack retains normal completion"), Run.Context.Tick(0.0f), EStateTreeRunStatus::Succeeded);
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeleeContactLifecycle, "IronicRPG.RPGAI.StateTree.Melee.ContactLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMeleeContactLifecycle::RunTest(const FString& Parameters)
{
	for (int32 Case = 0; Case < 5; ++Case)
	{
		FMeleeWorld World(false, true);
		FActorSpawnParameters Spawn;
		Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		ACharacter* Defender = World.World->SpawnActor<ACharacter>(FVector(0, 0, 100), FRotator::ZeroRotator, Spawn);
		UCombatComponent* DefenderCombat = NewObject<UCombatComponent>(Defender);
		Defender->AddInstanceComponent(DefenderCombat);
		DefenderCombat->RegisterComponent();
		World.Target = Defender;
		CastChecked<ARPGAIController>(World.Controller)->CurrentEngagementTarget = Defender;
		World.Pawn->SetActorLocation(FVector(120, 0, 100));
		UStateTree* Tree = MakeMeleeTree(*this, false, 120);
		if (!Tree) { return false; }
		FMeleeRun Run(World, *Tree);
		TestEqual(TEXT("Real melee action executes at its unchanged short start range"), Run.Start(), EStateTreeRunStatus::Running);
		UMeleeContactSubsystem* Contacts = World.World->GetSubsystem<UMeleeContactSubsystem>();
		FMeleeContactSettings Settings;
		TestTrue(TEXT("Real GAS execution publishes a hold for the actual defender"), Contacts->Query(Defender, Settings).bHolding);
		if (Case == 0) { World.Ability->Finish(); }
		if (Case == 1) { World.Ability->Finish(true); }
		if (Case == 2) { World.Controller->UnPossess(); }
		if (Case == 3) { Run.Data()->ExecutionTimeout = 0.1f; }
		if (Case == 4) { CastChecked<ARPGAIController>(World.Controller)->CurrentEngagementTarget = nullptr; }
		TestEqual(TEXT("Completion or invalidation settles the action"), Run.Context.Tick(0.2f),
			Case == 0 ? EStateTreeRunStatus::Succeeded : EStateTreeRunStatus::Failed);
		World.World->Tick(LEVELTICK_TimeOnly, 0.4f);
		TestFalse(TEXT("Every lifecycle exit releases contact before the heartbeat lease would expire"), Contacts->Query(Defender, Settings).bActive);
	}
	FMeleeWorld World(true, true);
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ACharacter* Defender = World.World->SpawnActor<ACharacter>(FVector(0, 0, 100), FRotator::ZeroRotator, Spawn);
	UCombatComponent* DefenderCombat = NewObject<UCombatComponent>(Defender);
	Defender->AddInstanceComponent(DefenderCombat);
	DefenderCombat->RegisterComponent();
	World.Target = Defender;
	CastChecked<ARPGAIController>(World.Controller)->CurrentEngagementTarget = Defender;
	UStateTree* Tree = MakeMeleeTree(*this, false, 120);
	if (!Tree) { return false; }
	FMeleeRun Run(World, *Tree);
	Run.Start();
	UMeleeContactSubsystem* Contacts = World.World->GetSubsystem<UMeleeContactSubsystem>();
	FMeleeContactSettings Settings;
	TestTrue(TEXT("Admitted approach publishes pressure before reaching start range"), Contacts->Query(Defender, Settings).bActive);
	TestFalse(TEXT("Approach does not pretend the ability has already begun"), Contacts->Query(Defender, Settings).bHolding);
	World.Pawn->GetCharacterMovement()->SetMovementMode(MOVE_None);
	Run.Context.Tick(0.1f);
	World.World->Tick(LEVELTICK_TimeOnly, 0.4f);
	TestFalse(TEXT("A stunned approach stops pressuring its defender"), Contacts->Query(Defender, Settings).bActive);
	World.Pawn->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
	World.Pawn->SetActorLocation(FVector(120, 0, 100));
	Run.Context.Tick(0.2f);
	TestTrue(TEXT("Recovered approach executes without changing the range"), World.Ability->IsActive());
	TestTrue(TEXT("Execution immediately publishes the contact hold"), Contacts->Query(Defender, Settings).bHolding);
	return true;
}
#endif
