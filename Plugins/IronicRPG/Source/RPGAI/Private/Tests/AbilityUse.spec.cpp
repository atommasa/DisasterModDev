// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Tests/AbilityUseTestTypes.h"
#include "AI/CombatTerritory.h"
#include "AI/CombatTerritoryComponent.h"
#include "StateTree/AbilityUseExecution.h"
#include "StateTree/StateTreeExecuteAbilityTask.h"
#include "StateTree/MeleeContactSubsystem.h"
#include "StateTree/MeleeContactSettings.h"
#include "StateTree/StrafeSlotSubsystem.h"
#include "Components/StateTreeAIComponent.h"
#include "Components/CapsuleComponent.h"
#include "Controllers/RPGPlayerController.h"
#include "Targeting/AbilityTask_AimAtActionTarget.h"
#include "Components/StateTreeAIComponentSchema.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "StateTree.h"
#include "StateTreeEditorData.h"
#include "StateTreeCompiler.h"
#include "StateTreeCompilerLog.h"
#include "StateTreeExecutionContext.h"
#include "Misc/AutomationTest.h"
#include "UObject/UnrealType.h"

namespace AbilityUseTests
{
	const FRPGId TestSkillId(FName(TEXT("TestAbilityUse")));
	void Bool(UAbilityAsset* Asset, FName Name, bool Value)
	{
		FindFProperty<FBoolProperty>(UAbilityAsset::StaticClass(), Name)->SetPropertyValue_InContainer(Asset, Value);
	}
	struct FWorld
	{
		UWorld* World;
		AAbilityUseTestCharacter* Source;
		ABaseCharacter* Target;
		AAbilityUseTestController* Controller;
		UAbilityUseTestASC* ASC;
		UAbilityAsset* Asset;
		UAbilityUseTestAbility* Ability;
		FGameplayAbilitySpecHandle Handle;
		FWorld()
		{
			const auto Values = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(true)
				.CreateNavigation(false).CreateAISystem(true).ShouldSimulatePhysics(false).CreateFXSystem(false);
			World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
			GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
			FActorSpawnParameters Spawn;
			Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			Source = World->SpawnActor<AAbilityUseTestCharacter>(FVector::ZeroVector, FRotator::ZeroRotator, Spawn);
			Target = World->SpawnActor<ABaseCharacter>(FVector(180, 0, 0), FRotator::ZeroRotator, Spawn);
			Controller = World->SpawnActor<AAbilityUseTestController>(Spawn);
			Controller->Possess(Source);
			Controller->CurrentEngagementTarget = Target;
			Source->SetTeamTag(FGameplayTag::RequestGameplayTag(TEXT("Team.Ally")));
			Target->SetTeamTag(FGameplayTag::RequestGameplayTag(TEXT("Team.Enemy")));
			Source->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
			for (AActor* Actor : { static_cast<AActor*>(Source), static_cast<AActor*>(Target) })
			{
				auto* Combat = NewObject<UCombatComponent>(Actor);
				Actor->AddInstanceComponent(Combat);
				Combat->RegisterComponent();
			}
			ASC = CastChecked<UAbilityUseTestASC>(Source->FindComponentByClass<UAbilityUseTestASC>());
			ASC->InitAbilityActorInfo(Source, Source);
			Asset = NewObject<UAbilityAsset>(ASC);
			Bool(Asset, TEXT("bRequiresAttackToken"), false);
			auto* Cost = FindFProperty<FStructProperty>(UAbilityAsset::StaticClass(), TEXT("DefaultCostSpec"))->ContainerPtrToValuePtr<FAbilityCostSpec>(Asset);
			Cost->CostPolicy = ECostPolicy::OnActivation;
			Handle = ASC->Grant(TestSkillId, Asset);
			Ability = CastChecked<UAbilityUseTestAbility>(ASC->FindAbilitySpecFromHandle(Handle)->GetPrimaryInstance());
		}
		~FWorld()
		{
			Controller->Selection = nullptr;
			Ability->DuringCommit = nullptr;
			Ability->SetCanBeCanceled(true);
			if (IsValid(ASC)) { ASC->CancelAllAbilities(); }
			World->DestroyWorld(false);
			GEngine->DestroyWorldContext(World);
		}
		FAbilityPreparationSettings& Settings()
		{
			return *FindFProperty<FStructProperty>(UAbilityAsset::StaticClass(), TEXT("PreparationSettings"))->ContainerPtrToValuePtr<FAbilityPreparationSettings>(Asset);
		}
		FAbilityTargetContext ActorTarget() { FAbilityTargetContext Result; Result.Mode = EAbilityTargetMode::Actor; Result.Actor = Target; return Result; }
		void SetProfile()
		{
			auto* Profile = NewObject<UCombatTargetingProfile>(Asset);
			Profile->bRequireLineOfSight = false;
			Profile->HalfAngle = 180;
			FindFProperty<FObjectPropertyBase>(UAbilityAsset::StaticClass(), TEXT("TargetingProfile"))->SetObjectPropertyValue_InContainer(Asset, Profile);
		}
	};
	UStateTree* MakeTree(FAutomationTestBase& Test, FWorld& World, FAbilityTargetContext Target, bool bLegacy = false)
	{
		auto* Tree = NewObject<UStateTree>();
		auto* Editor = NewObject<UStateTreeEditorData>(Tree);
		Tree->EditorData = Editor;
		Editor->Schema = NewObject<UStateTreeAIComponentSchema>(Editor);
		auto& Root = Editor->AddSubTree(TEXT("UseAbility"));
		FGuid TaskID;
		if (bLegacy)
		{
			auto& Task = Root.AddTask<FStateTreeMeleeAttackTask>();
			Task.GetInstanceData().AbilityId = TestSkillId;
			TaskID = Task.ID;
		}
		else
		{
			auto& Task = Root.AddTask<FStateTreeExecuteAbilityTask>();
			Task.GetInstanceData().AbilityId = TestSkillId;
			Task.GetInstanceData().Target = Target;
			Task.GetInstanceData().Target.Actor = nullptr;
			TaskID = Task.ID;
		}
		auto* Parameters = FindFProperty<FStructProperty>(UStateTreeEditorData::StaticClass(), TEXT("RootParameterPropertyBag"))
			->ContainerPtrToValuePtr<FInstancedPropertyBag>(Editor);
		Parameters->AddProperty(TEXT("Target"), EPropertyBagPropertyType::Object, AActor::StaticClass());
		FPropertyBindingPath TargetPath(TaskID);
		TargetPath.FromString(bLegacy ? TEXT("TargetActor") : TEXT("Target.Actor"));
		Editor->AddPropertyBinding(FPropertyBindingPath(Editor->GetRootParametersGuid(), TEXT("Target")), TargetPath);
		for (const auto& Desc : Editor->Schema->GetContextDataDescs())
		{
			if (Desc.Name == TEXT("AIController")) { Editor->AddPropertyBinding(FPropertyBindingPath(Desc.ID), FPropertyBindingPath(TaskID, TEXT("AIController"))); }
		}
		Root.AddTransition(EStateTreeTransitionTrigger::OnStateSucceeded, EStateTreeTransitionType::Succeeded);
		Root.AddTransition(EStateTreeTransitionTrigger::OnStateFailed, EStateTreeTransitionType::Failed);
		FStateTreeCompilerLog Log;
		FStateTreeCompiler Compiler(Log);
		if (!Compiler.Compile(*Tree)) { Log.DumpToLog(LogTemp); Test.AddError(TEXT("ExecuteAbility failed AI-schema compilation")); return nullptr; }
		return Tree;
	}
	struct FRun
	{
		FStateTreeInstanceData Instance;
		FStateTreeExecutionContext Context;
		FInstancedPropertyBag Params;
		FRun(FWorld& World, UStateTree& Tree) : Context(*World.Controller, Tree, Instance), Params(Tree.GetDefaultParameters())
		{
			Params.SetValueObject(TEXT("Target"), World.Target);
			Context.SetContextDataByName(TEXT("AIController"), FStateTreeDataView(World.Controller));
			Context.SetContextDataByName(TEXT("Actor"), FStateTreeDataView(World.Source));
		}
		EStateTreeRunStatus Start() { return Context.Start(Params.GetValue()); }
		~FRun() { Context.Stop(); }
	};
}
using namespace AbilityUseTests;

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAbilityUseStrategies, "IronicRPG.RPGAI.StateTree.AbilityUse.SkillStrategies",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAbilityUseStrategies::RunTest(const FString& Parameters)
{
	for (auto Strategy : { EAbilityPreparationStrategy::Melee, EAbilityPreparationStrategy::Immediate })
	{
		FWorld F;
		F.Settings().Strategy = Strategy;
		UStateTree* Tree = MakeTree(*this, F, F.ActorTarget());
		if (!Tree) { return false; }
		FRun Run(F, *Tree);
		TestEqual(TEXT("Same task starts either skill strategy"), Run.Start(), EStateTreeRunStatus::Running);
		TestTrue(TEXT("Real RPG GA starts"), F.Ability->IsActive());
		auto* Contacts = F.World->GetSubsystem<UMeleeContactSubsystem>();
		const auto Constraint = Contacts->Query(F.Target, FMeleeContactSettings());
		TestEqual(TEXT("Only melee creates pressure"), Constraint.bActive, Strategy == EAbilityPreparationStrategy::Melee);
		TestEqual(TEXT("Target is visible before commit"), F.Ability->TargetAtCommit.Get(), static_cast<AActor*>(F.Target));
		F.Ability->Finish();
		TestEqual(TEXT("Task waits for real GAS completion"), Run.Context.Tick(0.01f), EStateTreeRunStatus::Succeeded);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAbilityUseTargetBridge, "IronicRPG.RPGAI.StateTree.AbilityUse.TargetBridgeAndSelection",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAbilityUseTargetBridge::RunTest(const FString& Parameters)
{
	FWorld F;
	F.SetProfile();
	F.Settings().Strategy = EAbilityPreparationStrategy::Immediate;
	F.Controller->CurrentEngagementTarget = nullptr;
	F.Controller->Selection = [&](const FAbilityTargetSelectionContext& Context)
	{
		TestEqual(TEXT("Selected skill data reaches policy"), Context.Ability.AbilityId, TestSkillId);
		TestTrue(TEXT("Bounded profile candidates reach policy"), Context.Candidates.Contains(F.Target));
		return F.ActorTarget();
	};
	TSharedPtr<FAbilityUseExecution> Request = MakeShared<FAbilityUseExecution>();
	TestEqual(TEXT("Auto resolves through controller"), Request->Begin(F.Controller, TestSkillId, FAbilityTargetContext()), EStateTreeRunStatus::Running);
	TestEqual(TEXT("GA adopts requested actor despite no engagement"), F.Ability->GetActionTarget(), static_cast<AActor*>(F.Target));
	TestNull(TEXT("Casting does not overwrite engagement"), F.Controller->CurrentEngagementTarget.Get());
	TestEqual(TEXT("Context precedes commit"), F.Ability->TargetAtCommit.Get(), static_cast<AActor*>(F.Target));
	F.Controller->CurrentEngagementTarget = F.Source;
	TestEqual(TEXT("Engagement changes do not change this activation"), Request->Tick(0.01f), EStateTreeRunStatus::Running);
	F.Ability->Finish();
	TestEqual(TEXT("Normal end succeeds"), Request->Tick(0.01f), EStateTreeRunStatus::Succeeded);
	F.Controller->Selection = [&](const FAbilityTargetSelectionContext&) { auto Bad = F.ActorTarget(); Bad.Actor = F.Source; return Bad; };
	Request = MakeShared<FAbilityUseExecution>();
	TestEqual(TEXT("Policy cannot inject a noncandidate"), Request->Begin(F.Controller, TestSkillId, FAbilityTargetContext()), EStateTreeRunStatus::Failed);
	TestFalse(TEXT("Rejected selection cannot start GAS"), F.Ability->IsActive());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAbilityUseNoTarget, "IronicRPG.RPGAI.StateTree.AbilityUse.NoExternalAndLostActor",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAbilityUseNoTarget::RunTest(const FString& Parameters)
{
	FWorld F;
	F.Settings().Strategy = EAbilityPreparationStrategy::Immediate;
	TSharedPtr<FAbilityUseExecution> Request = MakeShared<FAbilityUseExecution>();
	TestEqual(TEXT("Auto no-profile buff starts without an external target"), Request->Begin(F.Controller, TestSkillId, FAbilityTargetContext()), EStateTreeRunStatus::Running);
	TestNull(TEXT("Buff does not adopt enemy engagement"), F.Ability->GetActionTarget());
	F.Ability->Finish();
	TestEqual(TEXT("Buff completes"), Request->Tick(0.01f), EStateTreeRunStatus::Succeeded);
	Request = MakeShared<FAbilityUseExecution>();
	TestEqual(TEXT("Explicit actor starts"), Request->Begin(F.Controller, TestSkillId, F.ActorTarget()), EStateTreeRunStatus::Running);
	F.Target->Destroy();
	TestEqual(TEXT("Lost actor fails rather than becoming no-target"), Request->Tick(0.01f), EStateTreeRunStatus::Failed);
	TestFalse(TEXT("Owned GA cancelled on target loss"), F.Ability->IsActive());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAbilityUseExitAndSync, "IronicRPG.RPGAI.StateTree.AbilityUse.ExitAndSynchronousEnd",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAbilityUseExitAndSync::RunTest(const FString& Parameters)
{
	FWorld F;
	F.Settings().Strategy = EAbilityPreparationStrategy::Immediate;
	UStateTree* Tree = MakeTree(*this, F, F.ActorTarget());
	if (!Tree) { return false; }
	{
		FRun Run(F, *Tree);
		Run.Start();
		TestTrue(TEXT("GA running before exit"), F.Ability->IsActive());
		Run.Context.Stop();
		TestFalse(TEXT("Exit cancels its activation"), F.Ability->IsActive());
	}
	F.Ability->bSynchronousEnd = true;
	{
		FRun Run(F, *Tree);
		Run.Start();
		TestEqual(TEXT("Synchronous end settles on the transition tick"), Run.Context.Tick(0.0f), EStateTreeRunStatus::Succeeded);
	}
	F.Ability->bSynchronousEnd = false;
	TSharedPtr<FAbilityUseExecution> Request = MakeShared<FAbilityUseExecution>();
	Request->Begin(F.Controller, TestSkillId, F.ActorTarget());
	F.Controller->UnPossess();
	TestEqual(TEXT("Control handoff cancels request"), Request->Tick(0.01f), EStateTreeRunStatus::Failed);
	TestFalse(TEXT("Handoff cancels only old owned GA"), F.Ability->IsActive());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAbilityUseTokenLifetime, "IronicRPG.RPGAI.StateTree.AbilityUse.UncancellableTokenLifetime",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAbilityUseTokenLifetime::RunTest(const FString& Parameters)
{
	FWorld F;
	F.Settings().Strategy = EAbilityPreparationStrategy::Immediate;
	F.Settings().ExecutionTimeout = 0.1f;
	Bool(F.Asset, TEXT("bRequiresAttackToken"), true);
	auto* Combat = F.Target->FindComponentByClass<UCombatComponent>();
	TSharedPtr<FAbilityUseExecution> Request = MakeShared<FAbilityUseExecution>();
	TestEqual(TEXT("Immediate with token requirement starts"), Request->Begin(F.Controller, TestSkillId, F.ActorTarget()), EStateTreeRunStatus::Running);
	TestEqual(TEXT("Skill requested one token"), Combat->GetAvailableCombatTokens(), 0);
	F.Ability->SetCanBeCanceled(false);
	TestEqual(TEXT("Execution timeout fails supervision"), Request->Tick(0.2f), EStateTreeRunStatus::Failed);
	TestTrue(TEXT("Uncancellable GA keeps running"), F.Ability->IsActive());
	TestEqual(TEXT("Token remains until actual end"), Combat->GetAvailableCombatTokens(), 0);
	Request.Reset();
	F.Ability->Finish();
	TestEqual(TEXT("Actual end returns token after request disposal"), Combat->GetAvailableCombatTokens(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAbilityUsePreparationFailures, "IronicRPG.RPGAI.StateTree.AbilityUse.PreparationFailuresAndSnapshot",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAbilityUsePreparationFailures::RunTest(const FString& Parameters)
{
	FWorld F;
	F.Settings().Strategy = EAbilityPreparationStrategy::Melee;
	F.Settings().ApproachTimeout = 0.1f;
	F.Source->GetCharacterMovement()->SetMovementMode(MOVE_None);
	TSharedPtr<FAbilityUseExecution> Request = MakeShared<FAbilityUseExecution>();
	TestEqual(TEXT("Melee waits during temporary lock"), Request->Begin(F.Controller, TestSkillId, F.ActorTarget()), EStateTreeRunStatus::Running);
	F.Settings().Strategy = EAbilityPreparationStrategy::Immediate;
	TestEqual(TEXT("Plan retains melee timeout despite asset editing"), Request->Tick(0.2f), EStateTreeRunStatus::Failed);
	TestEqual(TEXT("Bounded preparation timeout reported"), Request->GetFailure(), EAbilityUseFailure::PreparationTimeout);
	TestEqual(TEXT("Preparation did not activate"), F.Ability->Starts, 0);
	F.Settings().Strategy = static_cast<EAbilityPreparationStrategy>(255);
	Request = MakeShared<FAbilityUseExecution>();
	TestEqual(TEXT("Unknown strategy fails without fallback"), Request->Begin(F.Controller, TestSkillId, F.ActorTarget()), EStateTreeRunStatus::Failed);
	TestEqual(TEXT("Invalid strategy reported"), Request->GetFailure(), EAbilityUseFailure::InvalidConfiguration);
	F.Settings().Strategy = EAbilityPreparationStrategy::Immediate;
	F.Target->SetActorLocation(FVector(500, 0, 0));
	Request = MakeShared<FAbilityUseExecution>();
	TestEqual(TEXT("Immediate cannot silently approach out of range"), Request->Begin(F.Controller, TestSkillId, F.ActorTarget()), EStateTreeRunStatus::Failed);
	TestEqual(TEXT("Invalid target prevented costs"), F.Ability->Commits, 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAbilityUsePreparationCandidates, "IronicRPG.RPGAI.StateTree.AbilityUse.PreparationCandidates",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAbilityUsePreparationCandidates::RunTest(const FString& Parameters)
{
	FWorld F;
	F.SetProfile();
	auto* Profile = F.Asset->GetTargetingProfile().Get();
	Profile->HalfAngle = 10;
	Profile->MaxResults = 1;
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	auto* Other = F.World->SpawnActor<ABaseCharacter>(FVector(180, 90, 0), FRotator::ZeroRotator, Spawn);
	Other->SetTeamTag(FGameplayTag::RequestGameplayTag(TEXT("Team.Enemy")));
	F.Controller->Selection = [&](const FAbilityTargetSelectionContext& Context)
	{
		TestTrue(TEXT("Preparation supplies all candidates outside the acquisition cone"), Context.Candidates.Contains(Other) && Context.Candidates.Contains(F.Target));
		FAbilityTargetContext Result;
		Result.Mode = EAbilityTargetMode::Actor;
		Result.Actor = Other;
		return Result;
	};
	TSharedPtr<FAbilityUseExecution> Request = MakeShared<FAbilityUseExecution>();
	TestEqual(TEXT("Melee may turn toward selected candidate"), Request->Begin(F.Controller, TestSkillId, FAbilityTargetContext()), EStateTreeRunStatus::Running);
	TestFalse(TEXT("Turning does not prematurely activate"), F.Ability->IsActive());
	F.Source->SetActorRotation((Other->GetActorLocation() - F.Source->GetActorLocation()).Rotation());
	TestEqual(TEXT("Facing ready starts the same plan"), Request->Tick(0.2f), EStateTreeRunStatus::Running);
	TestEqual(TEXT("GA adopts chosen candidate"), F.Ability->GetActionTarget(), static_cast<AActor*>(Other));
	F.Ability->Finish();
	TestEqual(TEXT("Request completes"), Request->Tick(0.01f), EStateTreeRunStatus::Succeeded);
	F.Controller->Selection = [&](const FAbilityTargetSelectionContext&) { F.ASC->InitAbilityActorInfo(F.Source, F.Source); return F.ActorTarget(); };
	Request = MakeShared<FAbilityUseExecution>();
	TestEqual(TEXT("Policy reinitialization invalidates request"), Request->Begin(F.Controller, TestSkillId, FAbilityTargetContext()), EStateTreeRunStatus::Failed);
	TestEqual(TEXT("Generation invalidation is explicit"), Request->GetFailure(), EAbilityUseFailure::OwnerUnavailable);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAbilityUseReentryAndLegacy, "IronicRPG.RPGAI.StateTree.AbilityUse.ReentryAndLegacyFallback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAbilityUseReentryAndLegacy::RunTest(const FString& Parameters)
{
	FWorld F;
	F.SetProfile();
	F.Settings().Strategy = EAbilityPreparationStrategy::Immediate;
	F.Controller->SetFocus(F.Source);
	const float OriginalSpeed = F.Source->GetCharacterMovement()->MaxWalkSpeed;
	F.Ability->DuringCommit = [&]()
	{
		FAbilityTargetContext Nested;
		Nested.Mode = EAbilityTargetMode::NoExternalTarget;
		TestFalse(TEXT("Reentrant request cannot steal active spec"), F.ASC->TryActivateAbilityWithTarget(TestSkillId, Nested));
		TestEqual(TEXT("Original target survives reentry"), F.Ability->GetActionTarget(), static_cast<AActor*>(F.Target));
	};
	TSharedPtr<FAbilityUseExecution> Request = MakeShared<FAbilityUseExecution>();
	TestEqual(TEXT("Original request starts"), Request->Begin(F.Controller, TestSkillId, F.ActorTarget()), EStateTreeRunStatus::Running);
	F.Ability->DuringCommit = nullptr;
	TestEqual(TEXT("Immediate does not acquire focus"), F.Controller->GetFocusActor(), static_cast<AActor*>(F.Source));
	F.Ability->Finish();
	TestEqual(TEXT("Original request completes"), Request->Tick(0.01f), EStateTreeRunStatus::Succeeded);
	TestEqual(TEXT("Immediate preserves speed"), F.Source->GetCharacterMovement()->MaxWalkSpeed, OriginalSpeed);
	TestTrue(TEXT("Legacy still activates normally"), F.ASC->TryActivateAbilityById(TestSkillId, false));
	TestEqual(TEXT("Legacy acquires engagement without stale request"), F.Ability->GetActionTarget(), static_cast<AActor*>(F.Target));
	Request->Cancel();
	TestTrue(TEXT("Old request cannot cancel later activation"), F.Ability->IsActive());
	F.Ability->Finish();
	Request = MakeShared<FAbilityUseExecution>();
	Request->Begin(F.Controller, TestSkillId, F.ActorTarget());
	F.ASC->InitAbilityActorInfo(F.Source, F.Source);
	TestEqual(TEXT("Active request notices same-avatar generation change"), Request->Tick(0.01f), EStateTreeRunStatus::Failed);
	TestFalse(TEXT("Old generation activation cancelled"), F.Ability->IsActive());
	F.Controller->Selection = [&](const FAbilityTargetSelectionContext&) { F.ASC->DestroyComponent(); return F.ActorTarget(); };
	Request = MakeShared<FAbilityUseExecution>();
	TestEqual(TEXT("Destroyed ASC during selection fails safely"), Request->Begin(F.Controller, TestSkillId, FAbilityTargetContext()), EStateTreeRunStatus::Failed);
	TestEqual(TEXT("Destroyed ASC reports ownership loss"), Request->GetFailure(), EAbilityUseFailure::OwnerUnavailable);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAbilityUsePlayerPossession, "IronicRPG.RPGAI.StateTree.AbilityUse.PlayerPossessionDuringCast",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAbilityUsePlayerPossession::RunTest(const FString& Parameters)
{
	for (int32 TaskCase : { 0, 1, 2 })
	{
		const bool bLegacy = TaskCase == 2;
		for (bool bAim : { false, true })
		{
			FWorld F;
			F.SetProfile();
			if (TaskCase == 1) { F.Settings().Strategy = EAbilityPreparationStrategy::Immediate; }
			Bool(F.Asset, TEXT("bRequiresAttackToken"), true);
			F.Source->GetCharacterMovement()->bOrientRotationToMovement = false;
			auto* Settings = FindFProperty<FStructProperty>(UAbilityAsset::StaticClass(), TEXT("AimAssistSettings"))
				->ContainerPtrToValuePtr<FAbilityAimAssistSettings>(F.Asset);
			Settings->bEnabled = true;
			Settings->MaxCorrectionAngle = 180;
			UStateTree* Tree = MakeTree(*this, F, F.ActorTarget(), bLegacy);
			if (!Tree) { return false; }
			FStateTreeReference Reference;
			Reference.SetStateTree(Tree);
			Reference.SetPropertyOverridden(Reference.GetParameters().FindPropertyDescByName(TEXT("Target"))->ID, true);
			Reference.GetMutableParameters().SetValueObject(TEXT("Target"), F.Target);
			F.Controller->StateTreeComponent->SetStateTreeReference(Reference);
			F.Controller->StateTreeComponent->StartLogic();
			if (!TestTrue(TEXT("Real controller tree starts the cast"), F.Ability->IsActive())) { return false; }
			UAbilityTask_AimAtActionTarget* Aim = bAim ? F.Ability->StartActionTargetAim() : nullptr;
			if (bAim) { TestNotNull(TEXT("Real windup aim opens"), Aim); }
			ARPGPlayerController* Player = F.World->SpawnActor<ARPGPlayerController>();
			Player->PossessCharacter(F.Source);
			if (Aim && Aim->GetState() == EGameplayTaskState::Active) { Aim->TickTask(0.01f); }
			TestEqual(TEXT("Player takes the casting pawn"), Player->GetPawn().Get(), static_cast<APawn*>(F.Source));
			TestFalse(TEXT("AI state tree relinquishes control"), F.Controller->StateTreeComponent->IsRunning());
			TestTrue(TEXT("Player possession preserves the running cast"), F.Ability->IsActive());
			TestEqual(TEXT("The skill keeps its original action target"), F.Ability->GetActionTarget(), static_cast<AActor*>(F.Target));
			TestEqual(TEXT("Player takeover refreshes GAS controller info"), F.ASC->AbilityActorInfo->PlayerController.Get(), static_cast<APlayerController*>(Player));
			TestEqual(TEXT("Active handed-off skill retains its token"), F.Target->FindComponentByClass<UCombatComponent>()->GetAvailableCombatTokens(), 0);
			UCharacterMovementComponent* Movement = F.Source->GetCharacterMovement();
			TestFalse(TEXT("AI desired rotation cannot leak into player control"), Movement->bUseControllerDesiredRotation);
			const float PreviousYaw = F.Source->GetActorRotation().Yaw;
			Player->SetControlRotation(FRotator(0, PreviousYaw + 90, 0));
			Movement->PhysicsRotation(0.5f);
			TestTrue(TEXT("Camera yaw without movement cannot turn the possessed pawn"),
				FMath::Abs(FMath::FindDeltaAngleDegrees(PreviousYaw, F.Source->GetActorRotation().Yaw)) < 0.01f);
			if (F.Ability->IsActive())
			{
				TestNotNull(TEXT("Targeting remains usable after controller handoff"), F.Ability->StartActionTargetAim());
				F.Ability->Finish();
			}
			TestEqual(TEXT("True ability end returns the token"), F.Target->FindComponentByClass<UCombatComponent>()->GetAvailableCombatTokens(), 1);
			TestEqual(TEXT("True ability end releases casting movement lock"), Movement->MovementMode.GetValue(), MOVE_Walking);
			TestFalse(TEXT("Normal completion restores player rotation policy"), Movement->bUseControllerDesiredRotation);
			TestEqual(TEXT("Only one activation occurred"), F.Ability->Starts, 1);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAbilityUsePlayerPossessionBeforeCast, "IronicRPG.RPGAI.StateTree.AbilityUse.PlayerPossessionBeforeCast",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAbilityUsePlayerPossessionBeforeCast::RunTest(const FString& Parameters)
{
	for (bool bLegacy : { false, true })
	{
		FWorld F;
		F.SetProfile();
		Bool(F.Asset, TEXT("bRequiresAttackToken"), true);
		F.Source->SetActorRotation(FRotator(0, 90, 0));
		auto* Tree = MakeTree(*this, F, F.ActorTarget(), bLegacy);
		if (!Tree) { return false; }
		FStateTreeReference Reference;
		Reference.SetStateTree(Tree);
		Reference.SetPropertyOverridden(Reference.GetParameters().FindPropertyDescByName(TEXT("Target"))->ID, true);
		Reference.GetMutableParameters().SetValueObject(TEXT("Target"), F.Target);
		F.Controller->StateTreeComponent->SetStateTreeReference(Reference);
		F.Controller->StateTreeComponent->StartLogic();
		TestTrue(TEXT("AI is still preparing"), F.Controller->StateTreeComponent->IsRunning());
		TestFalse(TEXT("No skill has started during turn preparation"), F.Ability->IsActive());
		auto* Player = F.World->SpawnActor<ARPGPlayerController>();
		Player->PossessCharacter(F.Source);
		TestFalse(TEXT("Player takes over without auto-casting the pending attack"), F.Ability->IsActive());
		TestEqual(TEXT("Unused token is returned on preparation exit"), F.Target->FindComponentByClass<UCombatComponent>()->GetAvailableCombatTokens(), 1);
		TestFalse(TEXT("Preparation focus rotation is released"), F.Source->GetCharacterMovement()->bUseControllerDesiredRotation);
	}
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAbilityUseTerritoryReturn, "IronicRPG.RPGAI.StateTree.AbilityUse.TerritoryReturnCleanup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAbilityUseTerritoryReturn::RunTest(const FString& Parameters)
{
	for (auto Strategy : { EAbilityPreparationStrategy::Melee, EAbilityPreparationStrategy::Immediate })
	{
		FWorld F;
		F.Settings().Strategy = Strategy;
		F.SetProfile();
		Bool(F.Asset, TEXT("bRequiresAttackToken"), true);
		auto* Volume = F.World->SpawnActor<ACombatTerritory>();
		auto* Policy = NewObject<UCombatTerritoryComponent>(F.Source);
		F.Source->AddInstanceComponent(Policy);
		Policy->RegisterComponent();
		TestTrue(TEXT("Enemy explicitly binds its level territory"), Policy->BindTerritory());
		auto* Tree = MakeTree(*this, F, F.ActorTarget());
		if (!Tree) { return false; }
		FRun Run(F, *Tree);
		TestEqual(TEXT("Skill starts before displacement"), Run.Start(), EStateTreeRunStatus::Running);
		TestTrue(TEXT("Real GAS skill is active"), F.Ability->IsActive());
		F.Source->SetActorLocation(Volume->GetActorLocation() + FVector(3000, 0, 0));
		Policy->TickComponent(0.1f, LEVELTICK_All, nullptr);
		TestTrue(TEXT("Outside displacement latches return"), Policy->IsReturning());
		TestEqual(TEXT("Territory return interrupts the production skill task"), Run.Context.Tick(0.1f), EStateTreeRunStatus::Failed);
		TestFalse(TEXT("Return cancels the real active ability"), F.Ability->IsActive());
		TestFalse(TEXT("Return removes admitted contact pressure"),
			F.World->GetSubsystem<UMeleeContactSubsystem>()->Query(F.Target, FMeleeContactSettings()).bActive);
		TestEqual(TEXT("True GAS end releases its attack token"), F.Target->FindComponentByClass<UCombatComponent>()->GetAvailableCombatTokens(), 1);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAbilityUseCrowdedReadyPosition, "IronicRPG.RPGAI.StateTree.AbilityUse.CrowdedReadyPosition",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAbilityUseCrowdedReadyPosition::RunTest(const FString& Parameters)
{
	for (int32 NeighborCase : { 0, 1, 2 })
	{
		const bool bNeighbor = NeighborCase != 0;
		FWorld F;
		F.Source->SetActorLocation(FVector(0, 65, 0));
		F.Source->SetActorRotation((F.Target->GetActorLocation() - F.Source->GetActorLocation()).Rotation());
		TSharedPtr<FAbilityUseExecution> NeighborRequest;
		UAbilityUseTestAbility* NeighborAbility = nullptr;
		if (bNeighbor)
		{
			FActorSpawnParameters Spawn;
			Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			auto* Neighbor = F.World->SpawnActor<AAbilityUseTestCharacter>(FVector(0, NeighborCase == 2 ? -80 : -65, 0), FRotator::ZeroRotator, Spawn);
			Neighbor->SetActorRotation((F.Target->GetActorLocation() - Neighbor->GetActorLocation()).Rotation());
			Neighbor->SetTeamTag(FGameplayTag::RequestGameplayTag(TEXT("Team.Ally")));
			auto* Controller = F.World->SpawnActor<AAbilityUseTestController>(Spawn);
			Controller->Possess(Neighbor);
			Controller->CurrentEngagementTarget = F.Target;
			Neighbor->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
			auto* ASC = Neighbor->FindComponentByClass<UAbilityUseTestASC>();
			ASC->InitAbilityActorInfo(Neighbor, Neighbor);
			const auto Handle = ASC->Grant(TestSkillId, F.Asset);
			NeighborAbility = CastChecked<UAbilityUseTestAbility>(ASC->FindAbilitySpecFromHandle(Handle)->GetPrimaryInstance());
			NeighborRequest = MakeShared<FAbilityUseExecution>();
			TestEqual(TEXT("Neighbor can already attack from its own physical position"),
				NeighborRequest->Begin(Controller, TestSkillId, F.ActorTarget()), EStateTreeRunStatus::Running);
			if (!TestTrue(TEXT("Neighbor's real GA starts"), NeighborAbility->IsActive())) { return false; }
		}
		auto Request = MakeShared<FAbilityUseExecution>();
		Request->Begin(F.Controller, TestSkillId, F.ActorTarget());
		for (int32 Frame = 0; Frame < 3 && !F.Ability->IsActive(); ++Frame)
		{
			F.World->Tick(LEVELTICK_TimeOnly, 0.1f);
			if (NeighborRequest) { NeighborRequest->Tick(0.1f); }
			Request->Tick(0.1f);
		}
		TestTrue(TEXT("Already in range and facing: neighbor must not delay this cast"), F.Ability->IsActive());
		if (NeighborAbility) { TestTrue(TEXT("The neighboring cast is preserved rather than cancelled to free its sector"), NeighborAbility->IsActive()); }
		if (F.Ability->IsActive()) { F.Ability->Finish(); }
		if (NeighborAbility && NeighborAbility->IsActive()) { NeighborAbility->Finish(); }
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAbilityUseCloseDuelReadiness, "IronicRPG.RPGAI.StateTree.AbilityUse.CloseDuelReadiness",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAbilityUseCloseDuelReadiness::RunTest(const FString& Parameters)
{
	for (bool bDefenderAttacking : { false, true })
	{
		FWorld F;
		F.Target->Destroy();
		FActorSpawnParameters Spawn;
		Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		auto* Defender = F.World->SpawnActor<AAbilityUseTestCharacter>(FVector(100, 0, 0), FRotator(0, 180, 0), Spawn);
		F.Target = Defender;
		F.Controller->CurrentEngagementTarget = Defender;
		Defender->SetTeamTag(FGameplayTag::RequestGameplayTag(TEXT("Team.Enemy")));
		F.Source->GetCapsuleComponent()->SetCapsuleSize(34, 88);
		Defender->GetCapsuleComponent()->SetCapsuleSize(34, 88);
		auto* Combat = NewObject<UCombatComponent>(Defender);
		Defender->AddInstanceComponent(Combat);
		Combat->RegisterComponent();
		FindFProperty<FFloatProperty>(UAbilityAsset::StaticClass(), TEXT("StartRange"))->SetPropertyValue_InContainer(F.Asset, 120.0f);
		Bool(F.Asset, TEXT("bRequiresAttackToken"), true);
		F.SetProfile();
		TSharedPtr<FAbilityUseExecution> DefenderRequest;
		UAbilityUseTestAbility* DefenderAbility = nullptr;
		if (bDefenderAttacking)
		{
			auto* Controller = F.World->SpawnActor<AAbilityUseTestController>(Spawn);
			Controller->Possess(Defender);
			Controller->CurrentEngagementTarget = F.Source;
			Defender->GetCharacterMovement()->SetMovementMode(MOVE_Walking);
			auto* ASC = Defender->FindComponentByClass<UAbilityUseTestASC>();
			ASC->InitAbilityActorInfo(Defender, Defender);
			const auto Handle = ASC->Grant(TestSkillId, F.Asset);
			DefenderAbility = CastChecked<UAbilityUseTestAbility>(ASC->FindAbilitySpecFromHandle(Handle)->GetPrimaryInstance());
			DefenderRequest = MakeShared<FAbilityUseExecution>();
			FAbilityTargetContext Target;
			Target.Mode = EAbilityTargetMode::Actor;
			Target.Actor = F.Source;
			DefenderRequest->Begin(Controller, TestSkillId, Target);
			if (!TestTrue(TEXT("Defender attacks using its separate target token pool"), DefenderAbility->IsActive())) { return false; }
		}
		auto Request = MakeShared<FAbilityUseExecution>();
		Request->Begin(F.Controller, TestSkillId, F.ActorTarget());
		for (int32 Frame = 0; Frame < 3 && !F.Ability->IsActive(); ++Frame)
		{
			F.World->Tick(LEVELTICK_TimeOnly, 0.1f);
			if (DefenderRequest) { DefenderRequest->Tick(0.1f); }
			Request->Tick(0.1f);
		}
		TestTrue(TEXT("Valid 120cm range with 34cm capsules must not wait for the defender's attack to end"), F.Ability->IsActive());
		TestEqual(TEXT("Token admission already succeeded"), Combat->GetAvailableCombatTokens(), 0);
		if (F.Ability->IsActive()) { F.Ability->Finish(); }
		if (DefenderAbility && DefenderAbility->IsActive()) { DefenderAbility->Finish(); }
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeleeOccupiedReservationSafety, "IronicRPG.RPGAI.StateTree.AbilityUse.OccupiedReservationSafety",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMeleeOccupiedReservationSafety::RunTest(const FString& Parameters)
{
	FWorld F;
	F.Source->SetActorLocation(FVector(0, 65, 0));
	FActorSpawnParameters Spawn;
	Spawn.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	auto* Neighbor = F.World->SpawnActor<ACharacter>(FVector(0, -65, 0), FRotator::ZeroRotator, Spawn);
	auto* Future = F.World->SpawnActor<ACharacter>(FVector(-600, 0, 0), FRotator::ZeroRotator, Spawn);
	auto* Slots = F.World->GetSubsystem<UStrafeSlotSubsystem>();
	const float Radius = F.Source->GetCapsuleComponent()->GetScaledCapsuleRadius();
	TestTrue(TEXT("First actual footprint is reserved"), Slots->ReserveOccupied(F.Target, F.Source, 4, Radius));
	TestTrue(TEXT("Two separated bodies can occupy the same angular sector"), Slots->ReserveOccupied(F.Target, Neighbor, 4, Radius));
	TestFalse(TEXT("Planned movement still cannot claim an occupied angular sector"),
		Slots->Reserve(F.Target, Future, 4, FVector(-600, 0, 0), Radius + 20));
	Slots->Release(Neighbor);
	Neighbor->SetActorLocation(F.Source->GetActorLocation() + FVector(0, 60, 0));
	TestFalse(TEXT("Sharing a sector never permits overlapping bodies"), Slots->ReserveOccupied(F.Target, Neighbor, 4, Radius));
	Slots->Release(F.Source);
	F.Source->SetActorLocation(FVector(-800, 0, 0));
	TestTrue(TEXT("Vacating the real footprint makes the spatial claim available"), Slots->ReserveOccupied(F.Target, Neighbor, 4, Radius));
	return true;
}
#endif
