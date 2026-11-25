// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Tests/Abilities/ResolverLifecycleTestTypes.h"
#include "AbilitySystemComponent.h"
#include "Engine/Engine.h"
#include "Engine/LatentActionManager.h"
#include "LatentActions.h"
#include "Misc/AutomationTest.h"

namespace ResolverLifecycleTests
{
	struct FHitCheckLatentAction : FPendingLatentAction
	{
		UResolverLifecycleProbe* Probe;
		explicit FHitCheckLatentAction(UResolverLifecycleProbe* InProbe) : Probe(InProbe) {}
		virtual void UpdateOperation(FLatentResponse& Response) override { Probe->Emit(); }
	};

	struct FFixture
	{
		UWorld* World;
		UAbilitySystemComponent* ASC;
		UResolverLifecycleAbility* Ability;
		FGameplayAbilitySpecHandle Handle;
		UAnimNotifyState_TriggerEffect* Notify;
		FFixture()
		{
			const auto Values = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(false)
				.CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).CreateFXSystem(false);
			World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
			GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
			AActor* Owner = World->SpawnActor<AActor>();
			ASC = NewObject<UAbilitySystemComponent>(Owner);
			Owner->AddInstanceComponent(ASC);
			ASC->RegisterComponent();
			ASC->InitAbilityActorInfo(Owner, Owner);
			Handle = ASC->GiveAbility(FGameplayAbilitySpec(UResolverLifecycleAbility::StaticClass(), 1));
			Ability = CastChecked<UResolverLifecycleAbility>(ASC->FindAbilitySpecFromHandle(Handle)->GetPrimaryInstance());
			Notify = NewObject<UAnimNotifyState_TriggerEffect>(Ability);
			Notify->EffectTag = FGameplayTag::RequestGameplayTag(TEXT("Input.NormalAttack"));
		}
		UResolverLifecycleProbe* AddResolver(EEffectApplyPolicy Policy, bool bFallback = false)
		{
			auto* Resolver = NewObject<UResolverLifecycleProbe>(Ability);
			FAbilityEffectSpec Spec;
			Spec.TargetResolver = Resolver;
			Spec.ApplyPolicy = Policy;
			Spec.bIfNotificationMissed = bFallback;
			if (Policy == EEffectApplyPolicy::ByNotification) { Spec.EffectTag = Notify->EffectTag; }
			Specs.Add(Spec);
			Ability->SetSpecs(Specs);
			return Resolver;
		}
		void BeginNotify()
		{
			FGameplayEventData Data;
			Data.OptionalObject = Notify;
			ASC->HandleGameplayEvent(Ability_TriggerEffect_Start, &Data);
		}
		void Tick()
		{
			// TimerManager ticks once per global frame; advance two scoped frames to
			// activate pending timers and then execute them without ticking other worlds.
			TGuardValue<uint64> FrameGuard(GFrameCounter, GFrameCounter + 1);
			World->GetTimerManager().Tick(0.1f);
			++GFrameCounter;
			World->GetTimerManager().Tick(0.1f);
		}
		~FFixture()
		{
			ASC->CancelAllAbilities();
			World->DestroyWorld(false);
			GEngine->DestroyWorldContext(World);
		}
		TArray<FAbilityEffectSpec> Specs;
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FResolverEndsWithGATest, "IronicRPG.RPGCore.ResolverLifecycle.EndWithoutNotify",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FResolverEndsWithGATest::RunTest(const FString& Parameters)
{
	for (const bool bCancel : { false, true })
	{
		ResolverLifecycleTests::FFixture Fixture;
		auto* Resolver = Fixture.AddResolver(EEffectApplyPolicy::ByNotification);
		Fixture.ASC->TryActivateAbility(Fixture.Handle);
		Fixture.BeginNotify();
		TestEqual(TEXT("Notify Begin reaches the resolver"), Resolver->StartCount, 1);
		TestEqual(TEXT("An active hit check can apply its result"), Fixture.Ability->ApplyCount, 1);
		Fixture.World->GetLatentActionManager().AddNewAction(Resolver, 9876, new ResolverLifecycleTests::FHitCheckLatentAction(Resolver));
		Fixture.Ability->Finish(bCancel);
		TestEqual(TEXT("Ending GAS without Notify End delivers resolver cleanup once"), Resolver->EndCount, 1);
		TestFalse(TEXT("Ending GAS stops the resolver-owned repeating timer"), Fixture.World->GetTimerManager().IsTimerActive(Resolver->Timer));
		const int32 Applied = Fixture.Ability->ApplyCount;
		const int32 Samples = Resolver->SampleCount;
		Fixture.Tick();
		Fixture.World->GetLatentActionManager().ProcessLatentActions(Resolver, 0.1f);
		TestEqual(TEXT("No hit-check work survives ability end"), Resolver->SampleCount, Samples);
		Resolver->Emit();
		TestEqual(TEXT("Late resolver results cannot apply effects after GAS ended"), Fixture.Ability->ApplyCount, Applied);
		Fixture.Ability->SendNotifyEnd(Fixture.Notify);
		TestEqual(TEXT("A late Notify End does not clean the same session twice"), Resolver->EndCount, 1);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FResolverNotifyOwnershipTest, "IronicRPG.RPGCore.ResolverLifecycle.NotifyAndReuse",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FResolverNotifyOwnershipTest::RunTest(const FString& Parameters)
{
	ResolverLifecycleTests::FFixture Fixture;
	auto* Resolver = Fixture.AddResolver(EEffectApplyPolicy::ByNotification);
	Resolver->OnTargetResolved.AddDynamic(Resolver, &UResolverLifecycleProbe::Observe);
	Fixture.ASC->TryActivateAbility(Fixture.Handle);
	Fixture.BeginNotify();
	TestEqual(TEXT("Another subscriber cannot prevent the GA from subscribing"), Fixture.Ability->ApplyCount, 1);
	Fixture.Ability->SendNotifyEnd(Fixture.Notify);
	TestTrue(TEXT("Closing one hit window does not end GAS"), Fixture.Ability->IsActive());
	const int32 Applied = Fixture.Ability->ApplyCount;
	Resolver->Emit();
	TestEqual(TEXT("A closed hit window cannot apply results even while GAS is active"), Fixture.Ability->ApplyCount, Applied);
	TestTrue(TEXT("Unrelated resolver observers remain subscribed"), Resolver->ObserverCount > 0);
	Fixture.Ability->Finish();
	TestEqual(TEXT("Already-closed resolvers are not ended a second time by GAS"), Resolver->EndCount, 1);
	Fixture.ASC->TryActivateAbility(Fixture.Handle);
	Fixture.BeginNotify();
	TestEqual(TEXT("The same GAS instance can start a new resolver window"), Resolver->StartCount, 2);
	TestEqual(TEXT("The new activation binds exactly one GA subscriber"), Fixture.Ability->ApplyCount, Applied + 1);
	Fixture.Ability->Finish();
	TestEqual(TEXT("Each resolver session cleans up exactly once"), Resolver->EndCount, 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FResolverEndingEffectsTest, "IronicRPG.RPGCore.ResolverLifecycle.EndingEffects",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FResolverEndingEffectsTest::RunTest(const FString& Parameters)
{
	ResolverLifecycleTests::FFixture Fixture;
	auto* Fallback = Fixture.AddResolver(EEffectApplyPolicy::ByNotification, true);
	auto* BeforeEnd = Fixture.AddResolver(EEffectApplyPolicy::BeforeEndAbility);
	Fixture.ASC->TryActivateAbility(Fixture.Handle);
	Fixture.Ability->Finish();
	TestEqual(TEXT("Missed Notify fallback still resolves synchronously"), Fallback->StartCount, 1);
	TestEqual(TEXT("BeforeEnd policy still resolves synchronously"), BeforeEnd->StartCount, 1);
	TestEqual(TEXT("Only the two synchronous end effects apply"), Fixture.Ability->ApplyCount, 2);
	TestEqual(TEXT("Fallback cannot leave a resolver running"), Fallback->EndCount, 1);
	TestEqual(TEXT("BeforeEnd cannot leave a resolver running"), BeforeEnd->EndCount, 1);
	Fixture.Ability->Finish();
	TestEqual(TEXT("A repeated GAS end does not reapply ending effects"), Fixture.Ability->ApplyCount, 2);
	return true;
}
#endif
