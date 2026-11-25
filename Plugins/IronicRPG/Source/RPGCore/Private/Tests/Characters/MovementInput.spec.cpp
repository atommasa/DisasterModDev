// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Tests/Characters/MovementInputTestTypes.h"
#include "Characters/BaseCharacter.h"
#include "Characters/Components/RPGCharacterMovementComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "UObject/UnrealType.h"

namespace MovementInputTests
{
	struct FFixture
	{
		UWorld* World;
		ABaseCharacter* Character;
		URPGCharacterMovementComponent* Movement;
		UMovementInputTestObserver* Observer;

		FFixture()
		{
			const auto Values = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(false)
				.CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).CreateFXSystem(false);
			World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
			GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
			Character = World->SpawnActor<ABaseCharacter>();
			Character->InitializeComponents();
			Movement = CastChecked<URPGCharacterMovementComponent>(Character->GetCharacterMovement());
			// Keep physics disabled so zero actual movement cannot mask input detection.
			Movement->SetMovementMode(MOVE_None);
			Observer = NewObject<UMovementInputTestObserver>(Character);
			Movement->OnMovementInputStarted.AddDynamic(Observer, &UMovementInputTestObserver::OnStarted);
			Movement->OnMovementInputStopped.AddDynamic(Observer, &UMovementInputTestObserver::OnStopped);
		}

		void Tick() { static_cast<UActorComponent*>(Movement)->TickComponent(1.0f / 60.0f, LEVELTICK_All, &Movement->PrimaryComponentTick); }

		~FFixture()
		{
			World->DestroyWorld(false);
			GEngine->DestroyWorldContext(World);
		}
	};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovementInputPlayerTest, "IronicRPG.RPGCore.MovementInput.PlayerTransitions",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMovementInputPlayerTest::RunTest(const FString& Parameters)
{
	MovementInputTests::FFixture F;
	F.Tick();
	TestEqual(TEXT("Initially idle does not emit stopped"), F.Observer->StoppedCount, 0);
	F.Movement->CharacterMove(FVector::ForwardVector, 1.0f);
	F.Tick();
	TestEqual(TEXT("CharacterMove starts input with no displacement"), F.Observer->StartedCount, 1);
	TestTrue(TEXT("Input was consumed by the engine"), F.Movement->GetPendingInputVector().IsNearlyZero());
	F.Character->AddMovementInput(FVector::RightVector);
	F.Tick();
	TestEqual(TEXT("Direction change and standard pawn input do not restart"), F.Observer->StartedCount, 1);
	F.Movement->Velocity = FVector(600.0f, 0.0f, 0.0f);
	F.Tick();
	TestEqual(TEXT("Releasing input stops even with nonzero velocity"), F.Observer->StoppedCount, 1);
	F.Movement->Velocity = FVector(600.0f, 0.0f, 0.0f);
	F.Tick();
	TestEqual(TEXT("External velocity does not start input"), F.Observer->StartedCount, 1);
	TestEqual(TEXT("Remaining idle does not repeat stopped"), F.Observer->StoppedCount, 1);
	F.Movement->CharacterMove(FVector::ForwardVector, 0.0f);
	F.Tick();
	TestEqual(TEXT("Zero scale is not movement input"), F.Observer->StartedCount, 1);
	F.Movement->CharacterMove(FVector::ForwardVector, 1.0f);
	F.Tick();
	TestEqual(TEXT("New input starts again"), F.Observer->StartedCount, 2);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovementInputAIPathsTest, "IronicRPG.RPGCore.MovementInput.AIPaths",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMovementInputAIPathsTest::RunTest(const FString& Parameters)
{
	MovementInputTests::FFixture F;
	F.Movement->RequestPathMove(FVector::ForwardVector);
	F.Tick();
	TestEqual(TEXT("Acceleration-based AI path starts input"), F.Observer->StartedCount, 1);
	F.Movement->RequestDirectMove(FVector(300.0f, 0.0f, 0.0f), false);
	F.Tick();
	TestEqual(TEXT("Switching AI path mode keeps input active"), F.Observer->StartedCount, 1);
	TestEqual(TEXT("No false stop between input sources"), F.Observer->StoppedCount, 0);
	F.Movement->RequestDirectMove(FVector(300.0f, 0.0f, 0.0f), true);
	F.Tick();
	F.Tick();
	TestEqual(TEXT("No new AI request stops despite stale requested velocity"), F.Observer->StoppedCount, 1);
	F.Movement->RequestDirectMove(FVector::ZeroVector, false);
	F.Tick();
	TestEqual(TEXT("Zero direct request does not start"), F.Observer->StartedCount, 1);
	F.Movement->RequestDirectMove(FVector(300.0f, 0.0f, 0.0f), false);
	F.Tick();
	TestEqual(TEXT("New direct request starts again"), F.Observer->StartedCount, 2);
	F.Movement->RequestDirectMove(FVector(300.0f, 0.0f, 0.0f), false);
	F.Movement->StopActiveMovement();
	F.Tick();
	TestEqual(TEXT("Aborting direct movement clears input"), F.Observer->StoppedCount, 2);
	F.Movement->RequestDirectMove(FVector(300.0f, 0.0f, 0.0f), false);
	F.Movement->AddInputVector(FVector::RightVector);
	F.Movement->StopActiveMovement();
	F.Tick();
	TestEqual(TEXT("Aborting AI does not discard independent pawn input"), F.Observer->StartedCount, 3);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMovementInputBlueprintTest, "IronicRPG.RPGCore.MovementInput.BlueprintDelegates",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMovementInputBlueprintTest::RunTest(const FString& Parameters)
{
	for (const FName Name : { FName(TEXT("OnMovementInputStarted")), FName(TEXT("OnMovementInputStopped")) })
	{
		const FMulticastDelegateProperty* Property = FindFProperty<FMulticastDelegateProperty>(URPGCharacterMovementComponent::StaticClass(), Name);
		TestNotNull(TEXT("Reflected multicast delegate exists"), Property);
		if (Property) { TestTrue(TEXT("Blueprint can bind the event"), Property->HasAnyPropertyFlags(CPF_BlueprintAssignable)); }
	}
	return true;
}

#endif
