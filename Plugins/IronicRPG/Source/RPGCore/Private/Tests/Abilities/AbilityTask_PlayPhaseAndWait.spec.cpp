// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Tests/Abilities/AbilityTask_PlayPhaseAndWaitTestTypes.h"
#include "Abilities/AbilityTask_PlayPhaseAndWait.h"
#include "Abilities/Tasks/AbilityTask_PlayMontageAndWait.h"
#include "AbilitySystemComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "UObject/UnrealType.h"
#include "NativeGameplayTags.h"
#include "Characters/CharacterDataTypes.h"
#include "Animation/AnimMontage.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_PhaseWaitActiveTest, "Test.IronicRPG.PhaseWait.Active");

/** Injects native montage signals without needing animation rendering or a character chooser. */
struct FPhaseWaitTestAccess
{
	static UAbilityTask_PlayMontageAndWait* Attach(UAbilityTask_PlayPhaseAndWait* Task, UGameplayAbility* Ability,
		const FCharacterAnimEntry& Entry = FCharacterAnimEntry())
	{
		auto* Inner = Task->CreateMontageTask(Entry);
		Task->PlayMontageTask = Inner;
		Task->BindInnerTaskDelegates();
		return Inner;
	}
	static void Transition(UAbilityTask_PlayPhaseAndWait* Task)
	{
		Task->bHasBufferedComboInput = true;
		Task->BufferedComboInputTag = FGameplayTag::RequestGameplayTag(TEXT("Input.NormalAttack"));
		Task->HandleComboTransition(nullptr);
	}
};

namespace PhaseWaitTests
{
	bool Commit(UAbilityTask_PlayPhaseAndWait* Task)
	{
		UFunction* Function = Task->FindFunction(TEXT("CommitComboTransition"));
		if (!Function) { return false; }
		struct { bool ReturnValue = false; } Params;
		Task->ProcessEvent(Function, &Params);
		return Params.ReturnValue;
	}

	struct FFixture
	{
		UWorld* World;
		UAbilitySystemComponent* ASC;
		UPhaseWaitTestAbility* Ability;
		UAbilityTask_PlayPhaseAndWait* Phase;
		UAbilityTask_PlayMontageAndWait* Inner;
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
			const auto Handle = ASC->GiveAbility(FGameplayAbilitySpec(UPhaseWaitTestAbility::StaticClass(), 1));
			ASC->TryActivateAbility(Handle);
			Ability = CastChecked<UPhaseWaitTestAbility>(ASC->FindAbilitySpecFromHandle(Handle)->GetPrimaryInstance());
			Phase = MakePhase(0);
			Inner = FPhaseWaitTestAccess::Attach(Phase, Ability);
		}
		UAbilityTask_PlayPhaseAndWait* MakePhase(int32 Index)
		{
			auto* Task = UAbilityTask_PlayPhaseAndWait::PlayPhaseAndWaitProxy(Ability, NAME_None, Index);
			Task->OnInterrupted.AddDynamic(Ability, &UPhaseWaitTestAbility::ReceiveInterrupted);
			Task->OnCancelled.AddDynamic(Ability, &UPhaseWaitTestAbility::ReceiveCancelled);
			Task->OnCompleted.AddDynamic(Ability, &UPhaseWaitTestAbility::ReceiveCompleted);
			Task->OnComboTransition.AddDynamic(Ability, &UPhaseWaitTestAbility::ReceiveComboTransition);
			return Task;
		}
		~FFixture()
		{
			ASC->CancelAllAbilities();
			Phase->EndTask();
			Inner->EndTask();
			World->DestroyWorld(false);
			GEngine->DestroyWorldContext(World);
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPhaseWaitComboHandoffTest, "IronicRPG.RPGCore.PlayPhaseAndWait.ComboHandoff",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPhaseWaitComboHandoffTest::RunTest(const FString& Parameters)
{
	PhaseWaitTests::FFixture Fixture;
	UAbilityTask_PlayPhaseAndWait* Next = nullptr;
	UAbilityTask_PlayMontageAndWait* NextInner = nullptr;
	Fixture.Ability->TransitionAction = [&]
	{
		TestTrue(TEXT("The accepted branch commits before starting the next phase"), PhaseWaitTests::Commit(Fixture.Phase));
		Next = Fixture.MakePhase(1);
		NextInner = FPhaseWaitTestAccess::Attach(Next, Fixture.Ability);
		// Montage replacement can report the old phase's interruption synchronously.
		Fixture.Inner->OnInterrupted.Broadcast();
	};
	FPhaseWaitTestAccess::Transition(Fixture.Phase);
	TestTrue(TEXT("Replacing phase zero must leave the whole combo ability active"), Fixture.Ability->IsActive());
	TestEqual(TEXT("Handoff emits no terminal notifications"), Fixture.Ability->InterruptedCount + Fixture.Ability->CancelledCount
		+ Fixture.Ability->CompletedCount, 0);
	TestTrue(TEXT("The old outer task is retired"), Fixture.Phase->GetState() == EGameplayTaskState::Finished);
	TestTrue(TEXT("The old inner task is retired"), Fixture.Inner->GetState() == EGameplayTaskState::Finished);
	TestFalse(TEXT("A completed handoff cannot be committed twice"), PhaseWaitTests::Commit(Fixture.Phase));
	if (NextInner)
	{
		NextInner->OnInterrupted.Broadcast();
		TestEqual(TEXT("A real interruption of the current phase still reaches Blueprint"), Fixture.Ability->InterruptedCount, 1);
		TestFalse(TEXT("Current-phase interruption still ends the ability"), Fixture.Ability->IsActive());
		Next->EndTask();
		NextInner->EndTask();
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPhaseWaitRejectedBranchTest, "IronicRPG.RPGCore.PlayPhaseAndWait.RejectedBranch",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPhaseWaitRejectedBranchTest::RunTest(const FString& Parameters)
{
	PhaseWaitTests::FFixture Fixture;
	TestFalse(TEXT("Handoff outside the combo callback is rejected"), PhaseWaitTests::Commit(Fixture.Phase));
	FPhaseWaitTestAccess::Transition(Fixture.Phase);
	TestTrue(TEXT("Resolving an input without accepting a branch keeps the ability alive"), Fixture.Ability->IsActive());
	TestTrue(TEXT("An unaccepted branch keeps its current task"), Fixture.Phase->GetState() != EGameplayTaskState::Finished);
	Fixture.Inner->OnCompleted.Broadcast();
	TestEqual(TEXT("An unaccepted branch retains normal completion"), Fixture.Ability->CompletedCount, 1);
	TestFalse(TEXT("Normal completion reaches End Ability"), Fixture.Ability->IsActive());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPhaseWaitCancellationTest, "IronicRPG.RPGCore.PlayPhaseAndWait.ExternalCancellation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPhaseWaitCancellationTest::RunTest(const FString& Parameters)
{
	PhaseWaitTests::FFixture Fixture;
	Fixture.Phase->ExternalCancel();
	TestEqual(TEXT("External cancellation still reaches Blueprint once"), Fixture.Ability->CancelledCount, 1);
	TestFalse(TEXT("External cancellation can still end the ability"), Fixture.Ability->IsActive());
	Fixture.Inner->OnInterrupted.Broadcast();
	TestEqual(TEXT("Inner cleanup cannot emit another terminal event"), Fixture.Ability->InterruptedCount, 0);
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPhaseWaitLateInterruptionTest, "IronicRPG.RPGCore.PlayPhaseAndWait.LateInterruption",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPhaseWaitLateInterruptionTest::RunTest(const FString& Parameters)
{
	PhaseWaitTests::FFixture Fixture;
	TestTrue(TEXT("GAS applies the activation-owned tag while casting"), Fixture.ASC->HasMatchingGameplayTag(TAG_PhaseWaitActiveTest));
	Fixture.Inner->OnMontageBlendingOut(nullptr, false);
	TestTrue(TEXT("Normal blend out alone does not prematurely end the ability"), Fixture.Ability->IsActive());
	// A replacement montage during an existing blend out may only report an interrupted end.
	Fixture.Inner->OnMontageEnded(nullptr, true);
	TestEqual(TEXT("An interrupted montage end still reaches the outer phase"), Fixture.Ability->InterruptedCount, 1);
	TestFalse(TEXT("Late interruption ends the ability"), Fixture.Ability->IsActive());
	TestFalse(TEXT("GAS removes its activation-owned tag after late interruption"), Fixture.ASC->HasMatchingGameplayTag(TAG_PhaseWaitActiveTest));
	TestTrue(TEXT("The outer phase cannot remain alive after its montage ends"), Fixture.Phase->GetState() == EGameplayTaskState::Finished);
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPhaseWaitNormalEndTest, "IronicRPG.RPGCore.PlayPhaseAndWait.NormalMontageEnd",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPhaseWaitNormalEndTest::RunTest(const FString& Parameters)
{
	PhaseWaitTests::FFixture Fixture;
	Fixture.Inner->OnMontageBlendingOut(nullptr, false);
	TestTrue(TEXT("Blend out preserves the activation-owned tag until a terminal event"), Fixture.ASC->HasMatchingGameplayTag(TAG_PhaseWaitActiveTest));
	Fixture.Inner->OnMontageEnded(nullptr, false);
	TestEqual(TEXT("Normal montage end completes once"), Fixture.Ability->CompletedCount, 1);
	TestEqual(TEXT("Normal completion is not interrupted"), Fixture.Ability->InterruptedCount, 0);
	TestFalse(TEXT("Normal end releases the activation-owned tag"), Fixture.ASC->HasMatchingGameplayTag(TAG_PhaseWaitActiveTest));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPhaseWaitEarlyInterruptTest, "IronicRPG.RPGCore.PlayPhaseAndWait.EarlyMontageInterruption",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPhaseWaitEarlyInterruptTest::RunTest(const FString& Parameters)
{
	PhaseWaitTests::FFixture Fixture;
	Fixture.Inner->OnMontageBlendingOut(nullptr, true);
	Fixture.Inner->OnMontageEnded(nullptr, true);
	TestEqual(TEXT("An interrupted blend out and end notify only once"), Fixture.Ability->InterruptedCount, 1);
	TestFalse(TEXT("Early interruption ends the ability"), Fixture.Ability->IsActive());
	TestFalse(TEXT("Early interruption releases the activation-owned tag"), Fixture.ASC->HasMatchingGameplayTag(TAG_PhaseWaitActiveTest));
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPhaseWaitPlaybackSettings, "IronicRPG.RPGCore.PlayPhaseAndWait.PlaybackSettings",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPhaseWaitPlaybackSettings::RunTest(const FString& Parameters)
{
	PhaseWaitTests::FFixture F;
	FCharacterAnimEntry Entry;
	Entry.Montage = NewObject<UAnimMontage>();
	Entry.PlayRate = 0.75f;
	Entry.StartSection = TEXT("ChooserSection");
	Entry.StartTimeSeconds = 0.25f;
	Entry.AnimRootMotionTranslationScale = 0.5f;
	Entry.bStopWhenAbilityEnds = true;
	FCharacterAnimEntry Override;
	Override.Montage = NewObject<UAnimMontage>();
	Override.PlayRate = 1.5f;
	Override.StartSection = TEXT("AbilitySection");
	Override.StartTimeSeconds = 0.6f;
	Override.AnimRootMotionTranslationScale = 0.2f;
	Override.bStopWhenAbilityEnds = false;
	for (bool bOverride : { false, true })
	{
		auto* Phase = UAbilityTask_PlayPhaseAndWait::PlayPhaseAndWaitProxy(F.Ability, NAME_None, 0,
			FPhaseComboInputSettings(), bOverride, Override);
		auto* Inner = FPhaseWaitTestAccess::Attach(Phase, F.Ability, Entry);
		const FCharacterAnimEntry& Expected = bOverride ? Override : Entry;
		auto ReadFloat = [Inner](FName Name)
		{
			return FindFProperty<FFloatProperty>(Inner->GetClass(), Name)->GetPropertyValue_InContainer(Inner);
		};
		TestEqual(TEXT("Factory forwards the selected play rate"), ReadFloat(TEXT("Rate")), Expected.PlayRate);
		TestEqual(TEXT("Factory forwards start time"), ReadFloat(TEXT("StartTimeSeconds")), Expected.StartTimeSeconds);
		TestEqual(TEXT("Factory forwards root motion scale"), ReadFloat(TEXT("AnimRootMotionTranslationScale")), Expected.AnimRootMotionTranslationScale);
		TestTrue(TEXT("Factory forwards the selected start section"),
			FindFProperty<FNameProperty>(Inner->GetClass(), TEXT("StartSection"))->GetPropertyValue_InContainer(Inner) == Expected.StartSection);
		TestEqual(TEXT("Playback overrides preserve chooser stop-on-end policy"),
			FindFProperty<FBoolProperty>(Inner->GetClass(), TEXT("bStopWhenAbilityEnds"))->GetPropertyValue_InContainer(Inner), Entry.bStopWhenAbilityEnds);
		TestTrue(TEXT("Settings never replace the chooser-selected montage"),
			FindFProperty<FObjectPropertyBase>(Inner->GetClass(), TEXT("MontageToPlay"))->GetObjectPropertyValue_InContainer(Inner) == Entry.Montage.Get());
		TestTrue(TEXT("Late interruption remains enabled for the phase lifecycle"),
			FindFProperty<FBoolProperty>(Inner->GetClass(), TEXT("bAllowInterruptAfterBlendOut"))->GetPropertyValue_InContainer(Inner));
		Phase->EndTask();
		Inner->EndTask();
	}
	for (FName Name : { FName(TEXT("PlayRate")), FName(TEXT("StartSection")), FName(TEXT("StartTimeSeconds")),
		FName(TEXT("AnimRootMotionTranslationScale")) })
	{
		const FProperty* Property = FindFProperty<FProperty>(FCharacterAnimEntry::StaticStruct(), Name);
		TestTrue(TEXT("Playback settings are available to Blueprint Make/Split inputs"),
			Property->HasAnyPropertyFlags(CPF_BlueprintVisible) && !Property->HasAnyPropertyFlags(CPF_BlueprintReadOnly));
	}
	return true;
}
#endif
