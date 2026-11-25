// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Tests/Targeting/CombatTargetingTestTypes.h"
#include "Targeting/CombatTargetingLibrary.h"
#include "Controllers/RPGPlayerController.h"
#include "Characters/CharacterControlComponent.h"
#include "EnhancedPlayerInput.h"
#include "EnhancedInputSubsystems.h"
#include "InputAction.h"
#include "InputMappingContext.h"
#include "Engine/LocalPlayer.h"
#include "Math/PerspectiveMatrix.h"
#include "Math/InverseRotationMatrix.h"
#include "Math/TranslationMatrix.h"
#include "Targeting/AbilityTask_AimAtActionTarget.h"
#include "Abilities/AnimNotify_TriggerEffect.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "Characters/Components/CharacterAbilitySystemComponent.h"
#include "Characters/CombatSignalSubsystem.h"
#include "Characters/Components/CombatComponent.h"
#include "Controllers/RPGAIController.h"
#include "Components/BoxComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Misc/AutomationTest.h"
#include "UObject/UnrealType.h"

namespace CombatTargetingTests
{
	struct FFixture
	{
		UWorld* World;
		ACombatTargetingTestCharacter* Source;
		ABaseCharacter* Target;
		URPGAbilitySystemComponent* ASC;
		UCombatTargetingProfile* Profile;
		FCombatTargetingContext Context;
		FFixture()
		{
			const auto Values = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(true)
				.CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).CreateFXSystem(false);
			World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
			GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
			Source = Spawn<ACombatTargetingTestCharacter>(FVector::ZeroVector);
			Source->SetTeamTag(Team_Ally);
			Target = Spawn<ABaseCharacter>(FVector(200, 50, 0));
			Target->SetTeamTag(Team_Enemy);
			ASC = Source->FindComponentByClass<URPGAbilitySystemComponent>();
			ASC->InitAbilityActorInfo(Source, Source);
			Profile = NewObject<UCombatTargetingProfile>(Source);
			Profile->bRequireLineOfSight = false;
			Context.SourceActor = Source;
			Context.ExplicitCandidates = { Target };
		}
		template<typename T> T* Spawn(FVector Position)
		{
			FActorSpawnParameters Params;
			Params.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			return World->SpawnActor<T>(Position, FRotator::ZeroRotator, Params);
		}
		FCombatTargetingResult Query() { return UCombatTargetingLibrary::QueryTargets(Profile, Context); }
		FGameplayAbilitySpecHandle Give(UCombatTargetingTestAbility*& Ability, bool bRequire = false)
		{
			const auto Handle = ASC->GiveAbility(FGameplayAbilitySpec(UCombatTargetingTestAbility::StaticClass(), 1));
			Ability = CastChecked<UCombatTargetingTestAbility>(ASC->FindAbilitySpecFromHandle(Handle)->GetPrimaryInstance());
			auto* Asset = NewObject<UAbilityAsset>(Ability);
			FindFProperty<FObjectPropertyBase>(UAbilityAsset::StaticClass(), TEXT("TargetingProfile"))->SetObjectPropertyValue_InContainer(Asset, Profile);
			FindFProperty<FBoolProperty>(UAbilityAsset::StaticClass(), TEXT("bRequiresActionTarget"))->SetPropertyValue_InContainer(Asset, bRequire);
			auto* Settings = FindFProperty<FStructProperty>(UAbilityAsset::StaticClass(), TEXT("AimAssistSettings"))
				->ContainerPtrToValuePtr<FAbilityAimAssistSettings>(Asset);
			Settings->bEnabled = true;
			Settings->MaxDuration = 0.5f;
			Ability->InitAbilityFrom(Asset);
			Source->BuildContext = [this]() { return Context; };
			return Handle;
		}
		~FFixture()
		{
			Source->BuildContext = nullptr;
			ASC->CancelAllAbilities();
			World->DestroyWorld(false);
			GEngine->DestroyWorldContext(World);
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCombatTargetingQueryTest, "IronicRPG.RPGCore.Targeting.QueryContract",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCombatTargetingQueryTest::RunTest(const FString& Parameters)
{
	CombatTargetingTests::FFixture F;
	TestTrue(TEXT("Eligible hostile selected"), F.Query().Status == ECombatTargetQueryStatus::Success);
	F.Context.ExplicitCandidates = { F.Source, F.Target, F.Target };
	TestEqual(TEXT("Deduplicated and self excluded"), F.Query().Candidates.Num(), 1);
	F.Context.ExplicitCandidates.Reset();
	TestTrue(TEXT("Empty explicit set does not scan world"), F.Query().Candidates.IsEmpty());
	F.Context.PreferredTarget = F.Target;
	F.Context.PreferredPolicy = ECombatTargetPreference::Require;
	TestTrue(TEXT("Require cannot insert absent candidate"), F.Query().Candidates.IsEmpty());
	TestFalse(TEXT("Validation checks membership"), UCombatTargetingLibrary::ValidateTarget(F.Profile, F.Context, F.Target));
	F.Context.ExplicitCandidates = { F.Target };
	F.Target->SetTeamTag(Team_Ally);
	TestTrue(TEXT("Friendly rejected"), F.Query().Candidates.IsEmpty());
	F.Target->SetTeamTag(FGameplayTag());
	TestTrue(TEXT("Unknown team rejected"), F.Query().Candidates.IsEmpty());
	F.Target->SetTeamTag(Team_Enemy);
	auto* TargetASC = F.Target->FindComponentByClass<URPGAbilitySystemComponent>();
	const auto Dying = FGameplayTag::RequestGameplayTag(TEXT("Character.State.Dying"));
	TargetASC->AddLooseGameplayTag(Dying);
	TestTrue(TEXT("Dying rejected without destruction"), F.Query().Candidates.IsEmpty());
	TargetASC->RemoveLooseGameplayTag(Dying);
	F.Profile->RequiredTags.AddTag(Dying);
	TestTrue(TEXT("Required tags enforced"), F.Query().Candidates.IsEmpty());
	F.Profile->RequiredTags.Reset();
	F.Context.CandidateSource = ECombatCandidateSource::NearbyOverlap;
	TestEqual(TEXT("Bounded Pawn overlap finds target"), F.Query().Candidates.Num(), 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCombatTargetingGeometryTest, "IronicRPG.RPGCore.Targeting.GeometryAndInvalidInput",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCombatTargetingGeometryTest::RunTest(const FString& Parameters)
{
	CombatTargetingTests::FFixture F;
	for (const FVector P : { FVector(351, 0, 0), FVector(-100, 0, 0), FVector(150, 0, 151) })
	{
		F.Target->SetActorLocation(P);
		TestTrue(TEXT("Range, cone and height enforced"), F.Query().Candidates.IsEmpty());
	}
	F.Target->SetActorLocation(FVector(350, 0, 150));
	TestEqual(TEXT("Inclusive boundary"), F.Query().Candidates.Num(), 1);
	F.Target->SetActorLocation(FVector::ZeroVector);
	const auto Coincident = F.Query();
	TestEqual(TEXT("Coincident target accepted"), Coincident.Candidates.Num(), 1);
	if (!Coincident.Candidates.IsEmpty()) { TestEqual(TEXT("Coincident angle is zero"), Coincident.Candidates[0].Angle, 0.0f); }
	F.Profile->DistanceWeight = -1.0f;
	TestTrue(TEXT("Invalid weights"), F.Query().Status == ECombatTargetQueryStatus::InvalidProfile);
	F.Profile->DistanceWeight = 1.0f;
	F.Context.AimDirection = FVector::ZeroVector;
	TestTrue(TEXT("Invalid direction"), F.Query().Status == ECombatTargetQueryStatus::InvalidContext);
	F.Context.AimDirection = FVector::ForwardVector;
	CombatTargetingTests::FFixture Other;
	F.Context.ExplicitCandidates = { Other.Target };
	TestTrue(TEXT("Cross world rejected"), F.Query().Candidates.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCombatTargetingRankingTest, "IronicRPG.RPGCore.Targeting.RankingAndPreference",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCombatTargetingRankingTest::RunTest(const FString& Parameters)
{
	CombatTargetingTests::FFixture F;
	auto* Other = F.Spawn<ABaseCharacter>(FVector(200, -50, 0));
	Other->SetTeamTag(Team_Enemy);
	F.Profile->MaxResults = 2;
	F.Context.ExplicitCandidates = { Other, F.Target };
	const auto First = F.Query().Candidates[0].Actor;
	F.Context.ExplicitCandidates = { F.Target, Other };
	TestTrue(TEXT("Tie order independent of enumeration"), F.Query().Candidates[0].Actor == First);
	F.Context.PreferredTarget = Other;
	F.Context.PreferredPolicy = ECombatTargetPreference::Prefer;
	TestTrue(TEXT("Close-scoring preference retained"), F.Query().Candidates[0].Actor.Get() == Other);
	Other->SetActorLocation(FVector(340, 0, 0));
	F.Profile->DirectionWeight = 0.0f;
	TestTrue(TEXT("Better candidate beats preference"), F.Query().Candidates[0].Actor.Get() == F.Target);
	F.Context.PreferredPolicy = ECombatTargetPreference::Require;
	Other->SetActorLocation(FVector(400, 0, 0));
	TestTrue(TEXT("Invalid required target cannot switch"), F.Query().Candidates.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCombatTargetingLOSTest, "IronicRPG.RPGCore.Targeting.LineOfSight",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCombatTargetingLOSTest::RunTest(const FString& Parameters)
{
	CombatTargetingTests::FFixture F;
	F.Target->SetActorLocation(FVector(200, 0, 0));
	F.Profile->bRequireLineOfSight = true;
	auto* Wall = F.Spawn<AActor>(FVector(100, 0, 0));
	auto* Box = NewObject<UBoxComponent>(Wall);
	Wall->SetRootComponent(Box);
	Wall->AddInstanceComponent(Box);
	Box->SetBoxExtent(FVector(10, 30, 200));
	Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Box->SetCollisionResponseToAllChannels(ECR_Block);
	Box->RegisterComponent();
	Box->SetWorldLocation(FVector(100, 0, 0));
	TestTrue(TEXT("Wall blocks target"), F.Query().Candidates.IsEmpty());
	auto* Visible = F.Spawn<ABaseCharacter>(FVector(180, 180, 0));
	Visible->SetTeamTag(Team_Enemy);
	F.Context.ExplicitCandidates.Add(Visible);
	const auto Result = F.Query();
	TestEqual(TEXT("Later visible candidate considered"), Result.Candidates.Num(), 1);
	if (!Result.Candidates.IsEmpty()) { TestTrue(TEXT("Visible candidate selected"), Result.Candidates[0].Actor.Get() == Visible); }
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCombatTargetingActivationTest, "IronicRPG.RPGCore.Targeting.ActivationAndRequiredTarget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCombatTargetingActivationTest::RunTest(const FString& Parameters)
{
	CombatTargetingTests::FFixture F;
	UCombatTargetingTestAbility* Ability;
	const auto Handle = F.Give(Ability, true);
	F.Context.ExplicitCandidates.Reset();
	F.ASC->TryActivateAbility(Handle);
	TestFalse(TEXT("Missing required target ends"), Ability->IsActive());
	TestEqual(TEXT("No commit for missing required target"), Ability->Commits, 0);
	F.Context.ExplicitCandidates = { F.Target };
	F.ASC->TryActivateAbility(Handle);
	TestTrue(TEXT("Valid target remains active"), Ability->IsActive());
	TestTrue(TEXT("Target captured on GA"), Ability->GetActionTarget() == F.Target);
	TestEqual(TEXT("Committed once"), Ability->Commits, 1);
	Ability->Finish();
	TestNull(TEXT("End clears target"), Ability->GetActionTarget());
	Ability->DuringCommit = [Ability]() { Ability->Finish(); };
	F.ASC->TryActivateAbility(Handle);
	TestFalse(TEXT("Synchronous commit cancellation respected"), Ability->IsActive());
	TestNull(TEXT("No stale target after cancellation"), Ability->GetActionTarget());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCombatTargetingAimTest, "IronicRPG.RPGCore.Targeting.AimWindowAndCleanup",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCombatTargetingAimTest::RunTest(const FString& Parameters)
{
	CombatTargetingTests::FFixture F;
	UCombatTargetingTestAbility* Ability;
	const auto Handle = F.Give(Ability);
	auto* Movement = F.Source->GetCharacterMovement();
	Movement->bOrientRotationToMovement = true;
	F.ASC->TryActivateAbility(Handle);
	TestTrue(TEXT("Movement locked during casting"), Movement->MovementMode == MOVE_None);
	auto* Aim = Ability->StartActionTargetAim();
	if (!TestNotNull(TEXT("Aim available with MOVE_None"), Aim)) { return false; }
	Aim->TickTask(0.02f);
	const float Yaw = F.Source->GetActorRotation().Yaw;
	TestTrue(TEXT("Rate limited turn"), Yaw > 0.0f && Yaw <= 7.21f);
	auto* Notify = NewObject<UAnimNotify_TriggerEffect>(Ability);
	Notify->EffectTag = FGameplayTag::RequestGameplayTag(TEXT("Input.NormalAttack"));
	FGameplayEventData Event;
	Event.OptionalObject = Notify;
	F.ASC->HandleGameplayEvent(Ability_TriggerEffect_Start, &Event);
	F.Target->SetActorLocation(FVector(200, 150, 0));
	Aim->TickTask(0.1f);
	TestTrue(TEXT("No tracking after closure"), FMath::IsNearlyEqual(F.Source->GetActorRotation().Yaw, double(Yaw)));
	TestFalse(TEXT("Competing rotation suppressed through strike"), Movement->bOrientRotationToMovement);
	Ability->Finish();
	TestTrue(TEXT("Cancel restores orientation"), Movement->bOrientRotationToMovement);
	F.Source->SetActorRotation(FRotator::ZeroRotator);
	F.ASC->TryActivateAbility(Handle);
	auto* Next = Ability->StartActionTargetAim();
	if (!TestNotNull(TEXT("Aim available on reactivation"), Next)) { return false; }
	Aim->EndTask();
	TestFalse(TEXT("Late cleanup cannot release next task"), Movement->bOrientRotationToMovement);
	Next->TickTask(0.1f);
	Ability->Finish();
	TestTrue(TEXT("Reactivation restores orientation"), Movement->bOrientRotationToMovement);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCombatTargetingAITest, "IronicRPG.RPGCore.Targeting.AIExplicitTarget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCombatTargetingAITest::RunTest(const FString& Parameters)
{
	CombatTargetingTests::FFixture F;
	auto* AI = F.Spawn<ARPGAIController>(FVector::ZeroVector);
	AI->Possess(F.Source);
	AI->CurrentEngagementTarget = F.Target;
	UCombatTargetingTestAbility* Ability;
	const auto Handle = F.Give(Ability);
	F.ASC->TryActivateAbility(Handle);
	TestTrue(TEXT("AI captures engagement target"), Ability->GetActionTarget() == F.Target);
	Ability->Finish();
	AI->CurrentEngagementTarget = nullptr;
	F.ASC->TryActivateAbility(Handle);
	TestFalse(TEXT("AI cannot invent overlap targets"), Ability->IsActive());
	AI->CurrentEngagementTarget = F.Target;
	Ability->DuringCommit = [AI]() { AI->CurrentEngagementTarget = nullptr; };
	F.ASC->TryActivateAbility(Handle);
	TestFalse(TEXT("Target identity checked after commit reentry"), Ability->IsActive());
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCombatTargetingLimitsTest, "IronicRPG.RPGCore.Targeting.AimLimitsAndAvatarChange",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCombatTargetingLimitsTest::RunTest(const FString& Parameters)
{
	CombatTargetingTests::FFixture F;
	UCombatTargetingTestAbility* Ability;
	const auto Handle = F.Give(Ability);
	F.ASC->TryActivateAbility(Handle);
	auto* Aim = Ability->StartActionTargetAim();
	if (!TestNotNull(TEXT("Aim starts"), Aim)) { return false; }
	Aim->TickTask(0.6f);
	const double TimedYaw = F.Source->GetActorRotation().Yaw;
	F.Target->SetActorLocation(FVector(150, 150, 0));
	Aim->TickTask(0.1f);
	TestTrue(TEXT("Duration closes tracking even without a notify"), FMath::IsNearlyEqual(F.Source->GetActorRotation().Yaw, TimedYaw));
	Ability->Finish();
	F.Source->SetActorRotation(FRotator::ZeroRotator);
	F.ASC->TryActivateAbility(Handle);
	Aim = Ability->StartActionTargetAim();
	if (!TestNotNull(TEXT("Second window starts"), Aim)) { return false; }
	Aim->TickTask(0.05f);
	const double LimitedYaw = F.Source->GetActorRotation().Yaw;
	F.Target->SetActorLocation(FVector(50, 180, 0));
	Aim->TickTask(0.05f);
	TestTrue(TEXT("Total angle is measured from initial facing"), FMath::IsNearlyEqual(F.Source->GetActorRotation().Yaw, LimitedYaw));
	F.ASC->InitAbilityActorInfo(F.Source, F.Target);
	Aim->TickTask(0.01f);
	TestTrue(TEXT("Avatar change stops old task"), Aim->GetState() == EGameplayTaskState::Finished);
	TestNull(TEXT("Avatar change cannot transfer the old target through a new query"), Ability->StartActionTargetAim());
	Ability->Finish();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCombatTargetingReentryTest, "IronicRPG.RPGCore.Targeting.ContextReentryAndPlayerPreference",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCombatTargetingReentryTest::RunTest(const FString& Parameters)
{
	CombatTargetingTests::FFixture F;
	UCombatTargetingTestAbility* Ability;
	const auto Handle = F.Give(Ability);
	F.Source->BuildContext = [&F, Ability]() { Ability->Finish(); return F.Context; };
	F.ASC->TryActivateAbility(Handle);
	TestFalse(TEXT("Context callback can cancel activation"), Ability->IsActive());
	TestEqual(TEXT("Context cancellation prevents commit"), Ability->Commits, 0);
	F.Source->BuildContext = [&F]() { return F.Context; };
	auto* Signals = F.World->GetSubsystem<UCombatSignalSubsystem>();
	Signals->CombatTargetProvider.BindLambda([&F](AActor*) { return F.Target; });
	Signals->CombatTargetPinnedProvider.BindLambda([](AActor*) { return true; });
	F.Target->SetActorLocation(FVector(400, 0, 0));
	auto* Other = F.Spawn<ABaseCharacter>(FVector(150, 0, 0));
	Other->SetTeamTag(Team_Enemy);
	F.Context.ExplicitCandidates = { F.Target, Other };
	F.ASC->TryActivateAbility(Handle);
	TestTrue(TEXT("Optional player melee can swing when a pin is out of range"), Ability->IsActive());
	TestNull(TEXT("Hard lock never silently changes to another actor"), Ability->GetActionTarget());
	Ability->Finish();
	Signals->CombatTargetPinnedProvider.BindLambda([](AActor*) { return false; });
	F.ASC->TryActivateAbility(Handle);
	TestTrue(TEXT("Expired preference can select another eligible target"), Ability->GetActionTarget() == Other);
	Ability->Finish();
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCombatTargetingHitWindowTest, "IronicRPG.RPGCore.Targeting.HitWindowDeduplication",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCombatTargetingHitWindowTest::RunTest(const FString& Parameters)
{
	CombatTargetingTests::FFixture F;
	UCombatTargetingTestAbility* Ability;
	const auto Handle = F.Give(Ability);
	F.ASC->TryActivateAbility(Handle);
	auto* Resolver = Ability->OpenHitWindow();
	auto Data = UAbilitySystemBlueprintLibrary::AbilityTargetDataFromActor(F.Target);
	Data.Append(UAbilitySystemBlueprintLibrary::AbilityTargetDataFromActor(F.Target));
	Resolver->OnTargetResolved.Broadcast(Resolver, Data);
	Resolver->OnTargetResolved.Broadcast(Resolver, Data);
	TestEqual(TEXT("Same actor is damaged once per hit window, including repeating timer callbacks"), Ability->AppliedTargets, 1);
	Ability->OpenHitWindow();
	Resolver->OnTargetResolved.Broadcast(Resolver, Data);
	TestEqual(TEXT("A new window can hit the same actor again"), Ability->AppliedTargets, 2);
	Ability->Finish();
	Resolver->OnTargetResolved.Broadcast(Resolver, Data);
	TestEqual(TEXT("Late results after GA end are ignored"), Ability->AppliedTargets, 2);
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCombatTargetingPostDeathHitTest, "IronicRPG.RPGCore.Targeting.PostDeathHitWindow",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCombatTargetingPostDeathHitTest::RunTest(const FString& Parameters)
{
	for (const bool bWithProfile : { false, true })
	{
		CombatTargetingTests::FFixture F;
		auto* TargetASC = F.Target->FindComponentByClass<URPGAbilitySystemComponent>();
		TargetASC->InitAbilityActorInfo(F.Target, F.Target);
		auto* Attributes = NewObject<UCombatAttributeSet>(F.Target);
		TargetASC->AddAttributeSetSubobject(Attributes);
		TargetASC->SetNumericAttributeBase(UCombatAttributeSet::GetMaxHealthAttribute(), 100.0f);
		TargetASC->SetNumericAttributeBase(UCombatAttributeSet::GetHealthAttribute(), 10.0f);
		auto* Combat = NewObject<UCombatComponent>(F.Target);
		F.Target->AddInstanceComponent(Combat);
		Combat->RegisterComponent();
		const auto Dying = FGameplayTag::RequestGameplayTag(TEXT("Character.State.Dying"));
		const auto Dead = FGameplayTag::RequestGameplayTag(TEXT("Character.State.Dead"));
		const auto HitEvent = FGameplayTag::RequestGameplayTag(TEXT("Event.Combat.HitReact"));
		const auto DeathEvent = FGameplayTag::RequestGameplayTag(TEXT("Event.Combat.Death"));
		const TPair<FName, FGameplayTag> Tags[] = { {TEXT("DyingTag"), Dying}, {TEXT("DeadTag"), Dead},
			{TEXT("HitReactionEventTag"), HitEvent}, {TEXT("DeathEventTag"), DeathEvent} };
		for (const auto& Pair : Tags)
		{
			*FindFProperty<FStructProperty>(UCombatComponent::StaticClass(), Pair.Key)->ContainerPtrToValuePtr<FGameplayTag>(Combat) = Pair.Value;
		}
		Attributes->OnTakeDamage.AddUObject(Combat, &UCombatComponent::HandleDamage);
		Attributes->OnOutOfHealth.AddLambda([Combat, TargetASC, Dying](const FAttributeEventContext& Context)
		{
			if (!Combat->IsDeathRequested())
			{
				Combat->RequestDeath(Context);
				TargetASC->AddLooseGameplayTag(Dying);
				Combat->InitializePostDeathHitReaction();
			}
		});
		int32 HitEvents = 0;
		const auto Listener = TargetASC->GenericGameplayEventCallbacks.FindOrAdd(HitEvent)
			.AddLambda([&HitEvents](const FGameplayEventData*) { ++HitEvents; });
		UCombatTargetingTestAbility* Ability;
		const auto Handle = F.Give(Ability);
		Ability->bApplyRealEffects = true;
		auto* Asset = const_cast<UAbilityAsset*>(Ability->GetAbilityAsset());
		if (!bWithProfile)
		{
			FindFProperty<FObjectPropertyBase>(UAbilityAsset::StaticClass(), TEXT("TargetingProfile"))->SetObjectPropertyValue_InContainer(Asset, nullptr);
		}
		FAbilityEffectSpec Damage;
		Damage.EffectClass = UCombatTargetingTestDamageEffect::StaticClass();
		Damage.TargetResolver = NewObject<UAbilityTargetResolver>(Asset);
		FindFProperty<FArrayProperty>(UAbilityAsset::StaticClass(), TEXT("EffectSpecs"))
			->ContainerPtrToValuePtr<TArray<FAbilityEffectSpec>>(Asset)->Add(Damage);
		Ability->InitAbilityFrom(Asset);
		TestTrue(TEXT("Attack activates before lethal hit"), F.ASC->TryActivateAbility(Handle));
		const auto Data = UAbilitySystemBlueprintLibrary::AbilityTargetDataFromActor(F.Target);
		auto* Resolver = Ability->OpenHitWindow();
		Resolver->OnTargetResolved.Broadcast(Resolver, Data);
		TestEqual(TEXT("Lethal hit reduces health to zero"), Attributes->GetHealth(), 0.0f);
		TestEqual(TEXT("Lethal hit sends initial reaction"), HitEvents, 1);
		TestTrue(TEXT("Dying reaction window explicitly remains open"), Combat->CanReceivePostDeathHitReaction());
		TestFalse(TEXT("Dying is excluded from new acquisition"), UCombatTargetingLibrary::ValidateTarget(F.Profile, F.Context, F.Target));
		// A separate hit window represents a real follow-up hit, not a repeating resolver sample.
		Resolver = Ability->OpenHitWindow();
		Resolver->OnTargetResolved.Broadcast(Resolver, Data);
		TestEqual(bWithProfile ? TEXT("Profile-enabled hit reaches the open Dying reaction window")
			: TEXT("Legacy hit reaches the open Dying reaction window"), HitEvents, 2);
		int32 ExpectedHits = 2;
		if (bWithProfile)
		{
			Resolver->OnTargetResolved.Broadcast(Resolver, Data);
			TestEqual(TEXT("Repeated samples in the same hit window remain deduplicated"), HitEvents, ExpectedHits);
			Ability->Finish();
			TestTrue(TEXT("Optional untargeted swing can start while victim is Dying"), F.ASC->TryActivateAbility(Handle));
			TestNull(TEXT("New activation does not acquire a Dying victim"), Ability->GetActionTarget());
			Resolver = Ability->OpenHitWindow();
			Resolver->OnTargetResolved.Broadcast(Resolver, Data);
			++ExpectedHits;
			TestEqual(TEXT("A real hit from a later untargeted swing can still reach the open window"), HitEvents, ExpectedHits);
			F.Profile->BlockedTags.AddTag(Dying);
			Resolver = Ability->OpenHitWindow();
			Resolver->OnTargetResolved.Broadcast(Resolver, Data);
			TestEqual(TEXT("Author blocked tags still deny a Dying hit"), HitEvents, ExpectedHits);
			F.Profile->BlockedTags.Reset();
			F.Target->SetTeamTag(Team_Ally);
			Resolver = Ability->OpenHitWindow();
			Resolver->OnTargetResolved.Broadcast(Resolver, Data);
			TestEqual(TEXT("Open window does not bypass hostile team filtering"), HitEvents, ExpectedHits);
			F.Target->SetTeamTag(Team_Enemy);
		}
		Combat->EndPostDeathHitReaction();
		Resolver = Ability->OpenHitWindow();
		Resolver->OnTargetResolved.Broadcast(Resolver, Data);
		TestEqual(TEXT("Closed death hit window rejects further reactions"), HitEvents, ExpectedHits);
		Combat->InitializePostDeathHitReaction();
		TargetASC->AddLooseGameplayTag(Dead);
		Resolver = Ability->OpenHitWindow();
		Resolver->OnTargetResolved.Broadcast(Resolver, Data);
		TestEqual(TEXT("Dead tag closes reactions even while Dying tag remains"), HitEvents, ExpectedHits);
		TargetASC->GenericGameplayEventCallbacks.FindChecked(HitEvent).Remove(Listener);
		Attributes->OnOutOfHealth.Clear();
		Ability->Finish();
	}
	return true;
}

namespace PlayerViewTargetingTests
{
	void SetView(FCombatTargetingContext& Context, const FPlayerSoftTargetingSettings* Policy, FVector Origin, FRotator Rotation, float Aspect = 1.0f)
	{
		Context.bUsePlayerView = true;
		Context.PlayerSettings = *Policy;
		Context.View.bValid = true;
		Context.View.Origin = Origin;
		Context.View.AspectRatio = Aspect;
		const FMatrix Axes(FPlane(0, 0, 1, 0), FPlane(1, 0, 0, 0), FPlane(0, 1, 0, 0), FPlane(0, 0, 0, 1));
		Context.View.ViewProjection = FTranslationMatrix(-Origin) * FInverseRotationMatrix(Rotation) * Axes
			* FReversedZPerspectiveMatrix(PI / 4.0f, Aspect, 1.0f, 1.0f);
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayerViewGeometryTest, "IronicRPG.RPGCore.Targeting.PlayerView.ProjectionAndEligibility",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPlayerViewGeometryTest::RunTest(const FString& Parameters)
{
	CombatTargetingTests::FFixture F;
	FPlayerSoftTargetingSettings Settings;
	Settings.bPreferCameraLineOfSight = false;
	F.Profile->HalfAngle = 5.0f;
	F.Target->SetActorLocation(FVector(0, 200, 100));
	PlayerViewTargetingTests::SetView(F.Context, &Settings, FVector(0, -100, 0), FRotator(FMath::RadiansToDegrees(FMath::Atan(1.0 / 3.0)), 90, 0));
	TestEqual(TEXT("Camera pitch and yaw acquire outside the actor cone"), F.Query().Candidates.Num(), 1);
	F.Context.bUsePlayerView = false;
	TestTrue(TEXT("Legacy actor cone is preserved"), F.Query().Candidates.IsEmpty());
	TestTrue(TEXT("Acquired view target retains skill eligibility"), UCombatTargetingLibrary::ValidateTargetEligibility(F.Profile, F.Context, F.Target));
	F.Target->SetActorLocation(FVector(0, 351, 0));
	TestFalse(TEXT("Eligibility never extends skill range"), UCombatTargetingLibrary::ValidateTargetEligibility(F.Profile, F.Context, F.Target));
	F.Target->SetActorLocation(FVector(200, 0, 0));
	PlayerViewTargetingTests::SetView(F.Context, &Settings, FVector(300, 0, 0), FRotator::ZeroRotator);
	TestEqual(TEXT("Only eligible target behind camera remains selectable"), F.Query().Candidates.Num(), 1);
	PlayerViewTargetingTests::SetView(F.Context, &Settings, FVector::ZeroVector, FRotator::ZeroRotator, 2.0f);
	F.Target->SetActorLocation(FVector(200, 0, 150));
	TestEqual(TEXT("Outside vertical frustum remains selectable"), F.Query().Candidates.Num(), 1);
	F.Context.View.bValid = false;
	F.Context.AimDirection = FVector::ZeroVector;
	TestTrue(TEXT("Missing view and disabled actor facing fall back without cancellation"), F.Query().Status == ECombatTargetQueryStatus::Success);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayerViewStateTest, "IronicRPG.RPGCore.Targeting.PlayerView.StrictRankingAndFacingToggle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPlayerViewStateTest::RunTest(const FString& Parameters)
{
	CombatTargetingTests::FFixture F;
	FPlayerSoftTargetingSettings Settings;
	Settings.bPreferCameraLineOfSight = false;
	Settings.DistanceWeight = 0.0f;
	F.Target->SetActorLocation(FVector(250, 0, 0));
	auto* Other = F.Spawn<ABaseCharacter>(FVector(250, 60, 0));
	Other->SetTeamTag(Team_Enemy);
	F.Context.ExplicitCandidates = { Other, F.Target };
	PlayerViewTargetingTests::SetView(F.Context, &Settings, FVector::ZeroVector, FRotator::ZeroRotator);
	TestTrue(TEXT("Ranking precedes MaxResults truncation"), F.Query().Candidates[0].Actor.Get() == F.Target);
	F.Context.PreferredTarget = F.Target;
	F.Context.PreferredPolicy = ECombatTargetPreference::Prefer;
	F.Profile->SwitchScoreMargin = 1.0f;
	F.Target->SetActorLocation(FVector(250, 10, 0));
	Other->SetActorLocation(FVector(250, 0, 0));
	TestTrue(TEXT("Even a small improvement immediately beats a legal preferred candidate"), F.Query().Candidates[0].Actor.Get() == Other);
	F.Context.AimDirection = FVector::BackwardVector;
	TestTrue(TEXT("Disabled actor facing cannot affect ranking or tie breaks"), F.Query().Candidates[0].Actor.Get() == Other);
	F.Context.PlayerSettings.bUseActorFacing = true;
	F.Context.PlayerSettings.ActorFacingWeight = 100.0f;
	F.Context.AimDirection = F.Target->GetActorLocation().GetSafeNormal2D();
	TestTrue(TEXT("Optional actor facing contributes to ranking"), F.Query().Candidates[0].Actor.Get() == F.Target);
	F.Context.ExplicitCandidates = { Other };
	F.Context.AimDirection = FVector::BackwardVector;
	TestTrue(TEXT("Enabled facing never eliminates the only eligible target"), F.Query().Candidates[0].Actor.Get() == Other);
	F.Context.PlayerSettings.bUseActorFacing = false;
	F.Context.PlayerSettings.ScreenCenterWeight = 0.0f;
	F.Context.PlayerSettings.DistanceWeight = 0.0f;
	F.Context.View.bValid = false;
	TestTrue(TEXT("Zero effective weights still select by deterministic distance fallback"), F.Query().Status == ECombatTargetQueryStatus::Success);
	Other->SetTeamTag(Team_Ally);
	TestTrue(TEXT("No qualified candidates still returns NoTarget"), F.Query().Status == ECombatTargetQueryStatus::NoTarget);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayerViewAbilityTest, "IronicRPG.RPGCore.Targeting.PlayerView.AbilitySnapshotAndPinPriority",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPlayerViewAbilityTest::RunTest(const FString& Parameters)
{
	CombatTargetingTests::FFixture F;
	FPlayerSoftTargetingSettings PolicyValue;
	auto* Policy = &PolicyValue;
	Policy->bPreferCameraLineOfSight = false;
	F.Profile->HalfAngle = 5.0f;
	F.Target->SetActorLocation(FVector(0, 200, 0));
	auto* OldIntent = F.Spawn<ABaseCharacter>(FVector(150, 0, 0));
	OldIntent->SetTeamTag(Team_Enemy);
	F.Context.ExplicitCandidates = { F.Target, OldIntent };
	F.Context.PreferredTarget = F.Target;
	F.Context.PreferredPolicy = ECombatTargetPreference::Prefer;
	PlayerViewTargetingTests::SetView(F.Context, Policy, FVector(0, -100, 0), FRotator(0, 90, 0));
	auto* Signals = F.World->GetSubsystem<UCombatSignalSubsystem>();
	Signals->CombatTargetProvider.BindLambda([OldIntent](AActor*) { return OldIntent; });
	Signals->CombatTargetPinnedProvider.BindLambda([](AActor*) { return false; });
	UCombatTargetingTestAbility* Ability;
	const auto Handle = F.Give(Ability, true);
	auto* Settings = FindFProperty<FStructProperty>(UAbilityAsset::StaticClass(), TEXT("AimAssistSettings"))
		->ContainerPtrToValuePtr<FAbilityAimAssistSettings>(const_cast<UAbilityAsset*>(Ability->GetAbilityAsset()));
	Settings->MaxCorrectionAngle = 180.0f;
	F.ASC->TryActivateAbility(Handle);
	TestTrue(TEXT("Legal soft candidate overrides old combat intent and actor cone"), Ability->GetActionTarget() == F.Target);
	PlayerViewTargetingTests::SetView(F.Context, Policy, FVector::ZeroVector, FRotator::ZeroRotator);
	F.Context.PreferredTarget = OldIntent;
	auto* Aim = Ability->StartActionTargetAim();
	if (!TestNotNull(TEXT("Changed camera does not invalidate captured target"), Aim)) { return false; }
	Aim->TickTask(0.05f);
	TestTrue(TEXT("Aim validation does not reapply acquisition cone"), F.Source->GetActorRotation().Yaw > 0.0f);
	TestTrue(TEXT("Same GA target remains fixed"), Ability->GetActionTarget() == F.Target);
	TestTrue(TEXT("Preview does not publish combat target"), Signals->QueryCombatTarget(F.Source) == OldIntent);
	Ability->Finish();
	F.Source->SetActorRotation(FRotator::ZeroRotator);
	F.Context.PreferredTarget = F.Target;
	F.ASC->TryActivateAbility(Handle);
	TestTrue(TEXT("A legal stale preview cannot bypass this activation's ranking"), Ability->GetActionTarget() == OldIntent);
	Ability->Finish();
	Signals->CombatTargetPinnedProvider.BindLambda([](AActor*) { return true; });
	F.ASC->TryActivateAbility(Handle);
	TestTrue(TEXT("Explicit pin has priority"), Ability->GetActionTarget() == OldIntent);
	Ability->Finish();
	Signals->CombatTargetPinnedProvider.BindLambda([](AActor*) { return false; });
	F.Context.PreferredTarget = OldIntent;
	OldIntent->SetTeamTag(Team_Ally);
	PlayerViewTargetingTests::SetView(F.Context, Policy, FVector(0, -100, 0), FRotator(0, 90, 0));
	F.ASC->TryActivateAbility(Handle);
	TestTrue(TEXT("Illegal preview falls back to another legal view candidate"), Ability->GetActionTarget() == F.Target);
	Ability->Finish();
	Signals->CombatTargetPinnedProvider.BindLambda([](AActor*) { return true; });
	F.ASC->TryActivateAbility(Handle);
	TestTrue(TEXT("Invalid player pin cannot suppress an eligible soft fallback"), Ability->GetActionTarget() == F.Target);
	Ability->Finish();
	F.Context.View.bValid = false;
	F.Context.AimDirection = FVector::ZeroVector;
	F.ASC->TryActivateAbility(Handle);
	TestTrue(TEXT("Real GA activation still captures eligible fallback without view or facing"), Ability->IsActive() && Ability->GetActionTarget() == F.Target);
	Ability->Finish();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayerViewControllerTest, "IronicRPG.RPGCore.Targeting.PlayerView.ControllerStartupAndOptOut",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPlayerViewControllerTest::RunTest(const FString& Parameters)
{
	CombatTargetingTests::FFixture F;
	auto* Controller = F.Spawn<ARPGPlayerController>(FVector::ZeroVector);
	auto* Local = NewObject<ULocalPlayer>(GEngine);
	Local->PlayerController = Controller;
	Controller->Player = Local;
	Controller->Possess(F.Source);
	TestTrue(TEXT("Preview fixture has a real local controller"), Controller->IsLocalController());
	FCombatTargetingContext Context;
	Context.SourceActor = F.Source;
	TestTrue(TEXT("Player view mode enabled by default"), Controller->BuildPlayerTargetingContext(Context));
	TestTrue(TEXT("No viewport never substitutes actor view"), Context.bUsePlayerView && !Context.View.bValid);
	TestNull(TEXT("No stale startup candidate"), Controller->GetSoftTargetCandidate());
	F.Profile->AcquisitionRange = 250.0f;
	Controller->RecordSoftTargetSelection(F.Profile, F.Target);
	TestTrue(TEXT("Successful action publishes its selected candidate"), Controller->GetSoftTargetCandidate() == F.Target);
	F.Profile->AcquisitionRange = 100.0f;
	F.World->TimeSeconds += 0.1;
	Controller->Tick(0.1f);
	TestNull(TEXT("Preview shares the skill range instead of a separate controller range"), Controller->GetSoftTargetCandidate());
	F.Profile->AcquisitionRange = 350.0f;
	F.World->TimeSeconds += 0.1;
	Controller->Tick(0.1f);
	TestTrue(TEXT("Preview can reacquire with the same profile even without viewport"), Controller->GetSoftTargetCandidate() == F.Target);
	Controller->bEnablePlayerSoftTargeting = false;
	TestFalse(TEXT("Explicit legacy opt out supported"), Controller->BuildPlayerTargetingContext(Context));
	TestFalse(TEXT("Legacy geometry retained"), Context.bUsePlayerView);
	Controller->UnPossess();
	TestNull(TEXT("Unpossess clears preview"), Controller->GetSoftTargetCandidate());
	Controller->Player = nullptr;
	Local->PlayerController = nullptr;
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayerViewLOSTest, "IronicRPG.RPGCore.Targeting.PlayerView.CameraAndAbilityLineOfSight",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPlayerViewLOSTest::RunTest(const FString& Parameters)
{
	CombatTargetingTests::FFixture F;
	FPlayerSoftTargetingSettings Settings;
	F.Target->SetActorLocation(FVector(200, 0, 0));
	F.Profile->bRequireLineOfSight = true;
	auto* Wall = F.Spawn<AActor>(FVector(100, 0, 0));
	auto* Box = NewObject<UBoxComponent>(Wall);
	Wall->SetRootComponent(Box);
	Wall->AddInstanceComponent(Box);
	Box->SetBoxExtent(FVector(10, 30, 200));
	Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Box->SetCollisionResponseToAllChannels(ECR_Block);
	Box->RegisterComponent();
	Box->SetWorldLocation(FVector(100, 0, 0));
	const FVector Camera(0, 200, 0);
	PlayerViewTargetingTests::SetView(F.Context, &Settings, Camera, (F.Target->GetActorLocation() - Camera).Rotation());
	TestTrue(TEXT("Camera visibility cannot bypass skill LOS"), F.Query().Candidates.IsEmpty());
	F.Profile->bRequireLineOfSight = false;
	TestEqual(TEXT("Camera can see around character obstruction"), F.Query().Candidates.Num(), 1);
	PlayerViewTargetingTests::SetView(F.Context, &Settings, FVector::ZeroVector, FRotator::ZeroRotator);
	TestEqual(TEXT("Camera obstruction cannot veto the last skill-eligible candidate"), F.Query().Candidates.Num(), 1);
	TestTrue(TEXT("Skill validation shares the same eligibility"), UCombatTargetingLibrary::ValidateTarget(F.Profile, F.Context, F.Target));
	F.Profile->bRequireLineOfSight = true;
	TestFalse(TEXT("Reenabled skill LOS rejects the obstructed candidate"), UCombatTargetingLibrary::ValidateTarget(F.Profile, F.Context, F.Target));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayerViewParallaxTest, "IronicRPG.RPGCore.Targeting.PlayerView.CameraOffsetAndSourceRange",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPlayerViewParallaxTest::RunTest(const FString& Parameters)
{
	CombatTargetingTests::FFixture F;
	FPlayerSoftTargetingSettings PolicyValue;
	auto* Policy = &PolicyValue;
	Policy->bPreferCameraLineOfSight = false;
	Policy->DistanceWeight = 0.0f;
	F.Target->SetActorLocation(FVector(0, 300, 0));
	auto* ActorCenter = F.Spawn<ABaseCharacter>(FVector(200, 0, 0));
	ActorCenter->SetTeamTag(Team_Enemy);
	F.Context.ExplicitCandidates = { ActorCenter, F.Target };
	PlayerViewTargetingTests::SetView(F.Context, Policy, FVector(-300, 300, 0), FRotator::ZeroRotator);
	const auto Result = F.Query();
	TestEqual(TEXT("Shoulder camera parallax uses actual projected center"), Result.Candidates.Num(), 1);
	if (!Result.Candidates.IsEmpty()) { TestTrue(TEXT("Camera centered target wins over actor centered target"), Result.Candidates[0].Actor.Get() == F.Target); }
	F.Target->SetActorLocation(FVector(0, 400, 0));
	PlayerViewTargetingTests::SetView(F.Context, Policy, FVector(-20, 400, 0), FRotator::ZeroRotator);
	const auto RangeResult = F.Query();
	TestEqual(TEXT("One skill-eligible alternative remains"), RangeResult.Candidates.Num(), 1);
	if (!RangeResult.Candidates.IsEmpty()) { TestTrue(TEXT("Nearby camera cannot expand source acquisition range"), RangeResult.Candidates[0].Actor.Get() == ActorCenter); }
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayerViewAssetBridgeTest, "IronicRPG.RPGCore.Targeting.PlayerView.ProductionControllerBridge",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPlayerViewAssetBridgeTest::RunTest(const FString& Parameters)
{
	UClass* ControllerClass = LoadClass<ARPGPlayerController>(nullptr, TEXT("/Game/BP_Controller.BP_Controller_C"));
	if (!TestNotNull(TEXT("Production controller inherits native view bridge"), ControllerClass)) { return false; }
	TestTrue(TEXT("Production controller enables soft view targeting"), ControllerClass->GetDefaultObject<ARPGPlayerController>()->bEnablePlayerSoftTargeting);
	UClass* CharacterClass = LoadClass<ABaseCharacter>(nullptr, TEXT("/Game/Characters/BP_PlayableCharacter.BP_PlayableCharacter_C"));
	if (!TestNotNull(TEXT("Playable character loads"), CharacterClass)) { return false; }
	const UFunction* Build = CharacterClass->FindFunctionByName(TEXT("BuildAbilityTargetingContext"));
	TestTrue(TEXT("Playable character uses the native context bridge"), Build && Build->GetOuterUClass() == ABaseCharacter::StaticClass());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMoveRaySelectionTest, "IronicRPG.RPGCore.Targeting.MoveRay.WorldRayAndFallback",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMoveRaySelectionTest::RunTest(const FString& Parameters)
{
	CombatTargetingTests::FFixture F;
	FPlayerSoftTargetingSettings Settings;
	Settings.bPreferCameraLineOfSight = false;
	F.Profile->HalfAngle = 1.0f;
	F.Target->SetActorLocation(FVector(0, 200, 0));
	auto* Left = F.Spawn<ABaseCharacter>(FVector(0, -200, 0));
	auto* Center = F.Spawn<ABaseCharacter>(FVector(30, 0, 0));
	Left->SetTeamTag(Team_Enemy);
	Center->SetTeamTag(Team_Enemy);
	F.Context.ExplicitCandidates = { Center, Left, F.Target };
	PlayerViewTargetingTests::SetView(F.Context, &Settings, FVector(0, 0, 600), FRotator(-90, 0, 0));
	TestTrue(TEXT("Neutral input uses projected center"), F.Query().Candidates[0].Actor.Get() == Center);
	F.Context.MoveIntentDirection = FVector(0, 1, 0);
	TestTrue(TEXT("Right input selects along world ray from source"), F.Query().Candidates[0].Actor.Get() == F.Target);
	F.Context.MoveIntentDirection = FVector(0, -1, 0);
	TestTrue(TEXT("Reverse input excludes actors behind ray"), F.Query().Candidates[0].Actor.Get() == Left);
	F.Context.MoveIntentDirection = FVector(-1, 0, 0);
	TestTrue(TEXT("Empty direction falls back to center candidate"), F.Query().Candidates[0].Actor.Get() == Center);
	F.Context.MoveIntentDirection = FVector(0, 1, 0);
	F.Target->SetActorLocation(FVector(0, 200, 90));
	auto* FarAligned = F.Spawn<ABaseCharacter>(FVector(10, 300, 0));
	FarAligned->SetTeamTag(Team_Enemy);
	F.Context.ExplicitCandidates.Add(FarAligned);
	TestTrue(TEXT("3D perpendicular distance wins over nearer high target"), F.Query().Candidates[0].Actor.Get() == FarAligned);
	FarAligned->SetActorLocation(FVector(0, 300, 0));
	F.Target->SetActorLocation(FVector(0, 200, 0));
	TestTrue(TEXT("Equal ray distance prefers nearer actor"), F.Query().Candidates[0].Actor.Get() == F.Target);
	FarAligned->SetTeamTag(Team_Ally);
	F.Target->SetActorLocation(FVector(0, 400, 0));
	TestTrue(TEXT("World direction cannot expand ability range or accept friendlies"), F.Query().Candidates[0].Actor.Get() == Center);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMoveRayStateTest, "IronicRPG.RPGCore.Targeting.MoveRay.DirectionChangesAndSnapshot",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMoveRayStateTest::RunTest(const FString& Parameters)
{
	CombatTargetingTests::FFixture F;
	FPlayerSoftTargetingSettings Settings;
	Settings.bPreferCameraLineOfSight = false;
	F.Target->SetActorLocation(FVector(0, 200, 0));
	auto* Left = F.Spawn<ABaseCharacter>(FVector(0, -200, 0));
	Left->SetTeamTag(Team_Enemy);
	F.Context.ExplicitCandidates = { F.Target, Left };
	PlayerViewTargetingTests::SetView(F.Context, &Settings, FVector(0, 0, 600), FRotator(-90, 0, 0));
	F.Context.MoveIntentDirection = FVector(0, 1, 0);
	TestTrue(TEXT("Initial input selects right target"), F.Query().Candidates[0].Actor.Get() == F.Target);
	UCombatTargetingTestAbility* Ability;
	const auto Handle = F.Give(Ability, true);
	F.Context.PreferredTarget = F.Target;
	F.Context.PreferredPolicy = ECombatTargetPreference::Prefer;
	F.ASC->TryActivateAbility(Handle);
	TestTrue(TEXT("GA captures directional target"), Ability->GetActionTarget() == F.Target);
	F.Context.MoveIntentDirection = FVector(0, -1, 0);
	TestTrue(TEXT("Clear new direction overrides previous retention"), F.Query().Candidates[0].Actor.Get() == Left);
	TestTrue(TEXT("New input cannot replace same GA target"), Ability->GetActionTarget() == F.Target);
	Ability->Finish();
	F.Context.PreferredTarget = Left;
	F.ASC->TryActivateAbility(Handle);
	TestTrue(TEXT("Next GA captures new direction"), Ability->GetActionTarget() == Left);
	Ability->Finish();
	F.Context.PlayerSettings.MoveDirectionDistanceScale = -1;
	TestTrue(TEXT("Invalid active ranking settings reject the context"), F.Query().Status == ECombatTargetQueryStatus::InvalidContext);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMoveIntentInputTest, "IronicRPG.RPGCore.Targeting.MoveRay.EnhancedInputWhileCasting",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMoveIntentInputTest::RunTest(const FString& Parameters)
{
	CombatTargetingTests::FFixture F;
	auto* PC = F.Spawn<ARPGPlayerController>(FVector::ZeroVector);
	PC->Possess(F.Source);
	auto* Local = NewObject<ULocalPlayer>(GEngine);
	Local->PlayerController = PC;
	PC->Player = Local;
	auto* Input = NewObject<UEnhancedPlayerInput>(PC);
	PC->PlayerInput = Input;
	auto* Subsystem = NewObject<UEnhancedInputLocalPlayerSubsystem>(Local);
	auto* Mapping = NewObject<UInputMappingContext>();
	auto* Action = NewObject<UInputAction>();
	Action->ValueType = EInputActionValueType::Axis2D;
	Subsystem->AddMappingContext(Mapping, 0);
	auto* Control = NewObject<UCharacterControlComponent>(PC);
	PC->AddInstanceComponent(Control);
	auto SetObject = [Control](FName Name, UObject* Value)
	{
		FindFProperty<FObjectPropertyBase>(Control->GetClass(), Name)->SetObjectPropertyValue_InContainer(Control, Value);
	};
	SetObject(TEXT("Controller"), PC);
	SetObject(TEXT("InputSubsystem"), Subsystem);
	SetObject(TEXT("InputMappingContext"), Mapping);
	SetObject(TEXT("MoveAction"), Action);
	Control->UpdateControlledCharacter();
	PC->SetControlMode(ERPGControlMode::Gameplay);
	PC->SetControlRotation(FRotator(60, 90, 0));
	TArray<UInputComponent*> Stack;
	auto Evaluate = [&](FVector2D Value)
	{
		Input->InjectInputForAction(Action, FInputActionValue(Value), {}, {});
		Input->ProcessInputStack(Stack, 1.0f / 60.0f, false);
	};
	UCombatTargetingTestAbility* Ability;
	const auto Handle = F.Give(Ability);
	F.ASC->TryActivateAbility(Handle);
	TestTrue(TEXT("Real GA has movement locked"), F.Source->GetCharacterMovement()->MovementMode == MOVE_None);
	Evaluate(FVector2D(1, 0));
	TestTrue(TEXT("Current evaluated right action remains readable during casting"),
		Control->GetMoveIntentDirection(0.2f).Equals(FVector(-1, 0, 0), 0.001));
	Evaluate(FVector2D(0, 1));
	TestTrue(TEXT("Forward follows movement yaw without upward camera pitch"), Control->GetMoveIntentDirection(0.2f).Equals(FVector(0, 1, 0), 0.001));
	Evaluate(FVector2D(0.1, 0));
	TestTrue(TEXT("Analog dead zone is neutral"), Control->GetMoveIntentDirection(0.2f).IsZero());
	Evaluate(FVector2D::ZeroVector);
	TestTrue(TEXT("Release has no last-direction residue"), Control->GetMoveIntentDirection(0.2f).IsZero());
	Evaluate(FVector2D(1, 0));
	Subsystem->RemoveMappingContext(Mapping);
	TestTrue(TEXT("Disabled mapping rejects stale action value"), Control->GetMoveIntentDirection(0.2f).IsZero());
	Subsystem->AddMappingContext(Mapping, 0);
	PC->SetControlMode(ERPGControlMode::UI);
	TestTrue(TEXT("UI mode rejects movement intent"), Control->GetMoveIntentDirection(0.2f).IsZero());
	PC->SetControlMode(ERPGControlMode::Gameplay);
	Evaluate(FVector2D(1, 0));
	PC->FlushPressedKeys();
	TestTrue(TEXT("Flush prevents same-frame stale intent"), PC->GetTargetingMoveDirection().IsZero());
	Ability->Finish();
	PC->UnPossess();
	TestTrue(TEXT("Unpossess invalidates old character input"), Control->GetMoveIntentDirection(0.2f).IsZero());
	PC->Player = nullptr;
	Local->PlayerController = nullptr;
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMoveRayVisibilityTest, "IronicRPG.RPGCore.Targeting.MoveRay.VisibilityBeforeDirectionalChoice",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMoveRayVisibilityTest::RunTest(const FString& Parameters)
{
	CombatTargetingTests::FFixture F;
	FPlayerSoftTargetingSettings Settings;
	F.Target->SetActorLocation(FVector(0, 200, 0));
	auto* Center = F.Spawn<ABaseCharacter>(FVector(30, 0, 0));
	Center->SetTeamTag(Team_Enemy);
	F.Context.ExplicitCandidates.Add(Center);
	PlayerViewTargetingTests::SetView(F.Context, &Settings, FVector(0, 0, 600), FRotator(-90, 0, 0));
	F.Context.MoveIntentDirection = FVector(0, 1, 0);
	TestTrue(TEXT("Directional ranking selects off-center target"), F.Query().Candidates[0].Actor.Get() == F.Target);
	auto* Wall = F.Spawn<AActor>(FVector(0, 100, 300));
	auto* Box = NewObject<UBoxComponent>(Wall);
	Wall->SetRootComponent(Box);
	Wall->AddInstanceComponent(Box);
	Box->SetBoxExtent(FVector(30, 30, 20));
	Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	Box->SetCollisionResponseToAllChannels(ECR_Block);
	Box->RegisterComponent();
	Box->SetWorldLocation(FVector(0, 100, 300));
	TestTrue(TEXT("Occluded directional actor does not suppress visible central fallback"), F.Query().Candidates[0].Actor.Get() == Center);
	Box->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	F.Context.PlayerSettings.bUseMoveInputBias = false;
	TestTrue(TEXT("Disabling input preference restores central geometry"), F.Query().Candidates[0].Actor.Get() == Center);
	F.Context.PlayerSettings.bUseMoveInputBias = true;
	F.Target->SetActorLocation(FVector(0, 200, 0));
	PlayerViewTargetingTests::SetView(F.Context, &Settings, FVector(0, 0, -600), FRotator(-90, 0, 0));
	TestFalse(TEXT("Input still selects when every qualified candidate is behind the camera"), F.Query().Candidates.IsEmpty());
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayerProfilePoolTest, "IronicRPG.RPGCore.Targeting.PlayerView.ProfilePoolBeforeRanking",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPlayerProfilePoolTest::RunTest(const FString& Parameters)
{
	CombatTargetingTests::FFixture F;
	FPlayerSoftTargetingSettings Settings;
	Settings.bPreferCameraLineOfSight = false;
	F.Profile->HalfAngle = 1.0f;
	F.Target->SetActorLocation(FVector(-300, 0, 0));
	F.Target->FindComponentByClass<URPGAbilitySystemComponent>()->AddLooseGameplayTag(Team_Enemy);
	F.Profile->RequiredTags.AddTag(Team_Enemy);
	for (const FVector Position : { FVector(100, 0, 0), FVector(351, 0, 0), FVector(100, 0, 151) })
	{
		auto* Invalid = F.Spawn<ABaseCharacter>(Position);
		Invalid->SetTeamTag(Position.X == 100 && Position.Z == 0 ? Team_Ally : Team_Enemy);
		Invalid->FindComponentByClass<URPGAbilitySystemComponent>()->AddLooseGameplayTag(Team_Enemy);
	}
	auto* MissingTag = F.Spawn<ABaseCharacter>(FVector(200, 0, 0));
	MissingTag->SetTeamTag(Team_Enemy);
	F.Context.CandidateSource = ECombatCandidateSource::NearbyOverlap;
	F.Context.ExplicitCandidates.Reset();
	PlayerViewTargetingTests::SetView(F.Context, &Settings, FVector::ZeroVector, FRotator::ZeroRotator);
	F.Context.QueryOrigin = FVector(10000, 0, 0);
	F.Context.MoveIntentDirection = FVector::ForwardVector;
	const auto Result = F.Query();
	if (!TestEqual(TEXT("One qualified actor survives complete nearby pool filtering"), Result.Candidates.Num(), 1)) { return false; }
	TestTrue(TEXT("Only legal actor is selected despite camera, input and actor facing opposing it"), Result.Candidates[0].Actor.Get() == F.Target);
	TestTrue(TEXT("Nearby pool evaluated alternative characters before ranking"), Result.EvaluatedActors >= 5);
	F.Profile->BlockedTags.AddTag(Team_Enemy);
	TestTrue(TEXT("Profile blocked tags remain mandatory"), F.Query().Status == ECombatTargetQueryStatus::NoTarget);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPlayerInputSoftFalloffTest, "IronicRPG.RPGCore.Targeting.MoveRay.NoHardDirectionCutoff",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPlayerInputSoftFalloffTest::RunTest(const FString& Parameters)
{
	CombatTargetingTests::FFixture F;
	FPlayerSoftTargetingSettings Settings;
	Settings.bPreferCameraLineOfSight = false;
	Settings.ScreenCenterWeight = 0.0f;
	Settings.DistanceWeight = 0.0f;
	F.Target->SetActorLocation(FVector(-250, 150, 0));
	auto* Other = F.Spawn<ABaseCharacter>(FVector(-250, -200, 0));
	Other->SetTeamTag(Team_Enemy);
	F.Context.ExplicitCandidates = { Other, F.Target };
	PlayerViewTargetingTests::SetView(F.Context, &Settings, FVector::ZeroVector, FRotator::ZeroRotator);
	F.Context.MoveIntentDirection = FVector::ForwardVector;
	F.Profile->MaxResults = 2;
	auto Result = F.Query();
	if (!TestEqual(TEXT("All offscreen, backward-input candidates remain ranked"), Result.Candidates.Num(), 2)) { return false; }
	TestTrue(TEXT("Forward half-line distance selects the closer backward fallback"), Result.Candidates[0].Actor.Get() == F.Target);
	F.Context.ExplicitCandidates = { F.Target, Other };
	TestTrue(TEXT("Input enumeration order cannot change the best result"), F.Query().Candidates[0].Actor == Result.Candidates[0].Actor);
	F.Context.MoveIntentDirection = FVector::ZeroVector;
	F.Context.View.bValid = false;
	TestTrue(TEXT("No input, no view and zero active weights still choose an eligible actor"), F.Query().Candidates[0].Actor.Get() == F.Target);
	F.Context.PlayerSettings.MoveDirectionWeight = -1.0f;
	F.Context.PlayerSettings.bUseMoveInputBias = false;
	TestTrue(TEXT("Disabled input does not validate or consume its unused weight"), F.Query().Status == ECombatTargetQueryStatus::Success);
	return true;
}

#endif
