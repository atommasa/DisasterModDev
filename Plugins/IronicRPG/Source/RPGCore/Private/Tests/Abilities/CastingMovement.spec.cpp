// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Tests/Abilities/CastingMovementTestTypes.h"
#include "AbilitySystemComponent.h"
#include "Characters/Components/RPGCharacterMovementComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"

namespace CastingMovementTests
{
	struct FFixture
	{
		UWorld* World;
		ACastingMovementTestCharacter* Avatar;
		UAbilitySystemComponent* ASC;
		URPGCharacterMovementComponent* Movement;
		FFixture()
		{
			const auto Values = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(false)
				.CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).CreateFXSystem(false);
			World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
			GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
			AActor* Owner = World->SpawnActor<AActor>();
			Avatar = World->SpawnActor<ACastingMovementTestCharacter>();
			ASC = NewObject<UAbilitySystemComponent>(Owner);
			Owner->AddInstanceComponent(ASC);
			ASC->RegisterComponent();
			ASC->InitAbilityActorInfo(Owner, Avatar);
			Movement = CastChecked<URPGCharacterMovementComponent>(Avatar->GetCharacterMovement());
			Movement->SetMovementMode(MOVE_Walking);
		}
		FGameplayAbilitySpecHandle Give(UCastingMovementTestAbility*& OutAbility)
		{
			const auto Handle = ASC->GiveAbility(FGameplayAbilitySpec(UCastingMovementTestAbility::StaticClass(), 1));
			OutAbility = CastChecked<UCastingMovementTestAbility>(ASC->FindAbilitySpecFromHandle(Handle)->GetPrimaryInstance());
			OutAbility->InitAbilityFrom(NewObject<UAbilityAsset>(OutAbility));
			return Handle;
		}
		~FFixture()
		{
			Avatar->OnModeChanged = nullptr;
			ASC->CancelAllAbilities();
			World->DestroyWorld(false);
			GEngine->DestroyWorldContext(World);
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCastingMovementHandoffTest, "IronicRPG.RPGCore.CastingMovement.Handoff",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCastingMovementHandoffTest::RunTest(const FString& Parameters)
{
	for (const bool bCancel : { false, true })
	{
		CastingMovementTests::FFixture F;
		UCastingMovementTestAbility* A;
		UCastingMovementTestAbility* B;
		const auto HandleA = F.Give(A);
		const auto HandleB = F.Give(B);
		TestTrue(TEXT("A activates"), F.ASC->TryActivateAbility(HandleA));
		TestTrue(TEXT("A forbids movement"), F.Movement->MovementMode == MOVE_None);
		TestTrue(TEXT("B activates before A's interruption ends A"), F.ASC->TryActivateAbility(HandleB));
		A->Finish(bCancel);
		TestFalse(TEXT("A has ended"), A->IsActive());
		TestTrue(TEXT("B remains active"), B->IsActive());
		TestTrue(TEXT("Ending A preserves B's casting movement restriction"), F.Movement->MovementMode == MOVE_None);
		A->Finish(bCancel);
		TestTrue(TEXT("Repeated A end cannot release B's lock"), F.Movement->MovementMode == MOVE_None);
		B->Finish(bCancel);
		TestTrue(TEXT("Last end restores walking"), F.Movement->MovementMode == MOVE_Walking);
		TestTrue(TEXT("A reactivates"), F.ASC->TryActivateAbility(HandleA));
		A->Finish(bCancel);
		TestTrue(TEXT("B activates after A already ended"), F.ASC->TryActivateAbility(HandleB));
		TestTrue(TEXT("Cancel-before-activate also preserves B's restriction"), F.Movement->MovementMode == MOVE_None);
		B->Finish(bCancel);
		TestTrue(TEXT("B can activate again"), F.ASC->TryActivateAbility(HandleB));
		TestTrue(TEXT("A can overlap B in the reverse order"), F.ASC->TryActivateAbility(HandleA));
		B->Finish(bCancel);
		TestTrue(TEXT("Reverse order preserves A's restriction"), F.Movement->MovementMode == MOVE_None);
		A->Finish(bCancel);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCastingMovementRestorationTest, "IronicRPG.RPGCore.CastingMovement.Restoration",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCastingMovementRestorationTest::RunTest(const FString& Parameters)
{
	for (const EMovementMode Mode : { MOVE_Walking, MOVE_Falling, MOVE_Flying, MOVE_Swimming, MOVE_Custom, MOVE_None })
	{
		CastingMovementTests::FFixture F;
		UCastingMovementTestAbility* A;
		UCastingMovementTestAbility* B;
		const auto HandleA = F.Give(A);
		const auto HandleB = F.Give(B);
		const uint8 CustomMode = Mode == MOVE_Custom ? 7 : 0;
		F.Movement->SetMovementMode(Mode, CustomMode);
		F.ASC->TryActivateAbility(HandleA);
		F.ASC->TryActivateAbility(HandleB);
		B->Finish();
		TestTrue(TEXT("Ending the second lock first keeps the first lock"), F.Movement->MovementMode == MOVE_None);
		A->Finish();
		TestEqual(TEXT("Last release restores the original mode, including externally disabled movement"), F.Movement->MovementMode.GetValue(), Mode);
		TestEqual(TEXT("Custom sub-mode survives overlapping abilities"), F.Movement->CustomMovementMode, CustomMode);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCastingMovementExternalRequestTest, "IronicRPG.RPGCore.CastingMovement.ExternalRequests",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCastingMovementExternalRequestTest::RunTest(const FString& Parameters)
{
	CastingMovementTests::FFixture F;
	UCastingMovementTestAbility* A;
	const auto HandleA = F.Give(A);
	F.ASC->TryActivateAbility(HandleA);
	F.Movement->DisableMovement();
	A->Finish();
	TestTrue(TEXT("Travel disable during casting is not undone by GA end"), F.Movement->MovementMode == MOVE_None);
	F.Movement->SetMovementMode(MOVE_Walking);
	F.ASC->TryActivateAbility(HandleA);
	F.Movement->DisableMovement();
	F.Movement->SetMovementMode(MOVE_Walking);
	TestTrue(TEXT("Travel end cannot bypass a live casting lock"), F.Movement->MovementMode == MOVE_None);
	F.Movement->SetMovementMode(MOVE_Custom, 9);
	TestTrue(TEXT("An external custom mode is deferred while casting"), F.Movement->MovementMode == MOVE_None);
	A->Finish();
	TestTrue(TEXT("The latest requested mode is restored"), F.Movement->MovementMode == MOVE_Custom);
	TestEqual(TEXT("The latest custom sub-mode is restored"), F.Movement->CustomMovementMode, uint8(9));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCastingMovementFailedCommitTest, "IronicRPG.RPGCore.CastingMovement.FailedCommit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCastingMovementFailedCommitTest::RunTest(const FString& Parameters)
{
	CastingMovementTests::FFixture F;
	UCastingMovementTestAbility* A;
	UCastingMovementTestAbility* B;
	const auto HandleA = F.Give(A);
	const auto HandleB = F.Give(B);
	F.ASC->TryActivateAbility(HandleA);
	B->bFailCommit = true;
	F.ASC->TryActivateAbility(HandleB);
	TestFalse(TEXT("B ends when its activation commit fails"), B->IsActive());
	TestTrue(TEXT("B never releases A's restriction when it acquired no lock"), F.Movement->MovementMode == MOVE_None);
	A->Finish();
	F.Movement->SetMovementMode(MOVE_Falling);
	F.ASC->TryActivateAbility(HandleB);
	TestTrue(TEXT("A failed commit without another ability does not change the movement mode"), F.Movement->MovementMode == MOVE_Falling);
	B->bFailCommit = false;
	B->bEndDuringCommit = true;
	F.ASC->TryActivateAbility(HandleB);
	TestFalse(TEXT("A commit callback may synchronously end B"), B->IsActive());
	TestTrue(TEXT("Ended commit callbacks cannot acquire a late lock"), F.Movement->MovementMode == MOVE_Falling);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCastingMovementReentryTest, "IronicRPG.RPGCore.CastingMovement.Reentry",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCastingMovementReentryTest::RunTest(const FString& Parameters)
{
	CastingMovementTests::FFixture F;
	UCastingMovementTestAbility* A;
	UCastingMovementTestAbility* B;
	const auto HandleA = F.Give(A);
	const auto HandleB = F.Give(B);
	bool bEndedFromModeChange = false;
	F.Avatar->OnModeChanged = [&]
	{
		if (F.Movement->MovementMode == MOVE_None && !bEndedFromModeChange)
		{
			bEndedFromModeChange = true;
			A->Finish(true);
		}
	};
	F.ASC->TryActivateAbility(HandleA);
	TestTrue(TEXT("Movement-mode callback ends A during lock acquisition"), bEndedFromModeChange);
	TestFalse(TEXT("A ended synchronously"), A->IsActive());
	TestEqual(TEXT("Ended acquisitions create no waiting tasks"), A->GetRunningTaskCount(), 0);
	TestTrue(TEXT("Acquisition reentry leaves no lock behind"), F.Movement->MovementMode == MOVE_Walking);
	F.Avatar->OnModeChanged = nullptr;
	F.ASC->TryActivateAbility(HandleA);
	bool bStartedB = false;
	F.Avatar->OnModeChanged = [&]
	{
		if (F.Movement->MovementMode == MOVE_Walking && !bStartedB)
		{
			bStartedB = true;
			F.ASC->TryActivateAbility(HandleB);
		}
	};
	A->Finish();
	TestTrue(TEXT("Release callback can start B"), bStartedB && B->IsActive());
	TestTrue(TEXT("B's reentrant lock survives A's cleanup"), F.Movement->MovementMode == MOVE_None);
	F.Avatar->OnModeChanged = nullptr;
	B->Finish();
	TestTrue(TEXT("B eventually restores movement"), F.Movement->MovementMode == MOVE_Walking);
	bool bReactivatedA = false;
	const FDelegateHandle EndedHandle = F.ASC->OnAbilityEnded.AddLambda([&](const FAbilityEndedData& Data)
	{
		if (Data.AbilityThatEnded == A && !bReactivatedA)
		{
			bReactivatedA = true;
			F.ASC->TryActivateAbility(HandleA);
		}
	});
	bool bInterruptedFirstActivation = false;
	F.Avatar->OnModeChanged = [&]
	{
		if (F.Movement->MovementMode == MOVE_None && !bInterruptedFirstActivation)
		{
			bInterruptedFirstActivation = true;
			A->Finish(true);
		}
	};
	F.ASC->TryActivateAbility(HandleA);
	TestTrue(TEXT("End callback may reactivate the same instance during acquisition"), bReactivatedA && A->IsActive());
	TestEqual(TEXT("Only the new activation creates its two wait tasks"), A->GetRunningTaskCount(), 2);
	F.ASC->OnAbilityEnded.Remove(EndedHandle);
	F.Avatar->OnModeChanged = nullptr;
	A->Finish();
	TestTrue(TEXT("Same-instance reactivation leaves no old lock"), F.Movement->MovementMode == MOVE_Walking);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCastingMovementAvatarChangeTest, "IronicRPG.RPGCore.CastingMovement.AvatarChange",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCastingMovementAvatarChangeTest::RunTest(const FString& Parameters)
{
	CastingMovementTests::FFixture F;
	UCastingMovementTestAbility* A;
	const auto HandleA = F.Give(A);
	F.ASC->TryActivateAbility(HandleA);
	ABaseCharacter* Other = F.World->SpawnActor<ABaseCharacter>();
	Other->GetCharacterMovement()->SetMovementMode(MOVE_Flying);
	F.ASC->InitAbilityActorInfo(F.ASC->GetOwnerActor(), Other);
	A->Finish();
	TestTrue(TEXT("End releases the component on which the lock was acquired"), F.Movement->MovementMode == MOVE_Walking);
	TestTrue(TEXT("End never changes a replacement avatar's movement"), Other->GetCharacterMovement()->MovementMode == MOVE_Flying);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCastingMovementAllowedAbilityTest, "IronicRPG.RPGCore.CastingMovement.AllowedAbility",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCastingMovementAllowedAbilityTest::RunTest(const FString& Parameters)
{
	CastingMovementTests::FFixture F;
	UCastingMovementTestAbility* A;
	UCastingMovementTestAbility* B;
	const auto HandleA = F.Give(A);
	const auto HandleB = F.Give(B);
	B->SetAllowsMovement(true);
	F.ASC->TryActivateAbility(HandleB);
	TestTrue(TEXT("A movement-allowed ability does not acquire a lock"), F.Movement->MovementMode == MOVE_Walking);
	F.ASC->TryActivateAbility(HandleA);
	B->Finish();
	TestTrue(TEXT("Ending a movement-allowed ability does not release A's lock"), F.Movement->MovementMode == MOVE_None);
	A->SetAllowsMovement(true);
	A->Finish();
	TestTrue(TEXT("Release uses actual ownership even if the policy changed during casting"), F.Movement->MovementMode == MOVE_Walking);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCastingMovementHandleTest, "IronicRPG.RPGCore.CastingMovement.HandleOwnership",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCastingMovementHandleTest::RunTest(const FString& Parameters)
{
	CastingMovementTests::FFixture F;
	UObject* SourceA = F.ASC;
	UObject* SourceB = F.Avatar;
	FGuid HandleA;
	FGuid HandleB;
	TestFalse(TEXT("Null sources acquire no lock"), F.Movement->AcquireCastingMovementLock(nullptr, HandleA));
	TestFalse(TEXT("Rejected acquisitions publish no handle"), HandleA.IsValid());
	TestTrue(TEXT("A acquires a source-owned lock"), F.Movement->AcquireCastingMovementLock(SourceA, HandleA));
	const FGuid OriginalHandle = HandleA;
	TestFalse(TEXT("A live output handle cannot be overwritten"), F.Movement->AcquireCastingMovementLock(SourceA, HandleA));
	TestEqual(TEXT("Rejected duplicate acquisition preserves ownership"), HandleA, OriginalHandle);
	TestTrue(TEXT("B acquires an independent lock"), F.Movement->AcquireCastingMovementLock(SourceB, HandleB));
	TestFalse(TEXT("Another source cannot release A's handle"), F.Movement->ReleaseCastingMovementLock(SourceB, HandleA));
	TestFalse(TEXT("Unknown handles cannot release locks"), F.Movement->ReleaseCastingMovementLock(SourceA, FGuid::NewGuid()));
	TestTrue(TEXT("A can release its own handle"), F.Movement->ReleaseCastingMovementLock(SourceA, HandleA));
	TestFalse(TEXT("A released handle cannot be used twice"), F.Movement->ReleaseCastingMovementLock(SourceA, HandleA));
	TestTrue(TEXT("Invalid releases never restore movement over B"), F.Movement->MovementMode == MOVE_None);
	TestTrue(TEXT("B can release the final handle"), F.Movement->ReleaseCastingMovementLock(SourceB, HandleB));
	TestTrue(TEXT("Final valid release restores movement"), F.Movement->MovementMode == MOVE_Walking);
	HandleB.Invalidate();
	F.Movement->AcquireCastingMovementLock(SourceB, HandleB);
	TestFalse(TEXT("A stale handle cannot release a later activation"), F.Movement->ReleaseCastingMovementLock(SourceA, OriginalHandle));
	F.Movement->ReleaseCastingMovementLock(SourceB, HandleB);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCastingMovementDeferredEndTest, "IronicRPG.RPGCore.CastingMovement.DeferredEnd",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCastingMovementDeferredEndTest::RunTest(const FString& Parameters)
{
	CastingMovementTests::FFixture F;
	UCastingMovementTestAbility* A;
	UCastingMovementTestAbility* B;
	const auto HandleA = F.Give(A);
	const auto HandleB = F.Give(B);
	F.ASC->TryActivateAbility(HandleA);
	F.ASC->TryActivateAbility(HandleB);
	A->BeginAbilityScopeLock();
	A->Finish();
	TestTrue(TEXT("GAS defers the complete end while scope-locked"), A->IsActive());
	TestTrue(TEXT("Deferred end retains the movement restriction"), F.Movement->MovementMode == MOVE_None);
	A->EndAbilityScopeLock();
	TestFalse(TEXT("Scope unlock ends A"), A->IsActive());
	TestTrue(TEXT("Replayed end still preserves B's restriction"), F.Movement->MovementMode == MOVE_None);
	B->Finish();
	TestTrue(TEXT("B's final end restores movement"), F.Movement->MovementMode == MOVE_Walking);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCastingMovementTeardownTest, "IronicRPG.RPGCore.CastingMovement.Teardown",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCastingMovementTeardownTest::RunTest(const FString& Parameters)
{
	CastingMovementTests::FFixture F;
	UCastingMovementTestAbility* A;
	const auto HandleA = F.Give(A);
	F.ASC->TryActivateAbility(HandleA);
	F.Avatar->Destroy();
	A->Finish();
	TestTrue(TEXT("Late ability end never restores a destroyed avatar's movement"), F.Movement->MovementMode == MOVE_None);
	FGuid LateHandle;
	TestFalse(TEXT("Destroyed actors cannot acquire new casting locks"), F.Movement->AcquireCastingMovementLock(F.ASC, LateHandle));
	return true;
}
#endif
