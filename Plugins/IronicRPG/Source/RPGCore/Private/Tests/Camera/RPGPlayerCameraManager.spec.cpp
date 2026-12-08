// Copyright Ironic Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Camera/CameraComponent.h"
#include "Camera/RPGPlayerCameraManager.h"
#include "Camera/RPGSpringArmComponent.h"
#include "Components/BoxComponent.h"
#include "Engine/Engine.h"
#include "Engine/LocalPlayer.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "Misc/AutomationTest.h"

namespace RPGCameraTests
{
	constexpr float FrameTime = 1.0f / 64.0f;
	constexpr int32 BlendFrames = 32;
	const FRotator PlayerView(-12.0, 0.0, 0.0);

	struct FCameraPawn
	{
		ACharacter* Character = nullptr;
		URPGSpringArmComponent* Arm = nullptr;
		UCameraComponent* Camera = nullptr;
	};

	struct FFixture
	{
		FFixture()
		{
			const auto Values = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(true)
				.CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).CreateFXSystem(false);
			World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
			GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
			Controller = World->SpawnActor<APlayerController>();
			Controller->Player = NewObject<ULocalPlayer>(GEngine);
			Controller->Player->PlayerController = Controller;
			if (Controller->PlayerCameraManager) { Controller->PlayerCameraManager->Destroy(); }
			Manager = World->SpawnActor<ARPGPlayerCameraManager>();
			Controller->PlayerCameraManager = Manager;
			Manager->InitializeFor(Controller);

			Source = CreateCameraPawn(FVector::ZeroVector, FRotator::ZeroRotator);
			Target = CreateCameraPawn(FVector(850.0, 550.0, 0.0), FRotator(0.0, 110.0, 0.0));
			Controller->Possess(Source.Character);
			Controller->SetViewTarget(Source.Character);
			Controller->SetControlRotation(PlayerView);
			Step();
		}

		~FFixture()
		{
			World->DestroyWorld(false);
			GEngine->DestroyWorldContext(World);
		}

		FCameraPawn CreateCameraPawn(const FVector& Location, const FRotator& Rotation)
		{
			FCameraPawn Rig;
			Rig.Character = World->SpawnActor<ACharacter>(Location, Rotation);
			Rig.Arm = NewObject<URPGSpringArmComponent>(Rig.Character);
			Rig.Character->AddInstanceComponent(Rig.Arm);
			Rig.Arm->SetupAttachment(Rig.Character->GetRootComponent());
			Rig.Arm->SetRelativeLocation(FVector(0.0, 0.0, 50.0));
			Rig.Arm->TargetArmLength = 400.0f;
			Rig.Arm->SocketOffset = FVector(0.0, 35.0, 10.0);
			Rig.Arm->bUsePawnControlRotation = true;
			Rig.Arm->bDoCollisionTest = false;
			Rig.Arm->RegisterComponent();

			Rig.Camera = NewObject<UCameraComponent>(Rig.Character);
			Rig.Character->AddInstanceComponent(Rig.Camera);
			Rig.Camera->SetupAttachment(Rig.Arm, USpringArmComponent::SocketName);
			Rig.Camera->RegisterComponent();
			Rig.Camera->Activate();
			return Rig;
		}

		void PlaceWallBehindTarget()
		{
			AActor* Wall = World->SpawnActor<AActor>();
			UBoxComponent* Box = NewObject<UBoxComponent>(Wall);
			Wall->AddInstanceComponent(Box);
			Wall->SetRootComponent(Box);
			Box->SetBoxExtent(FVector(40.0, 500.0, 250.0));
			Box->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
			Box->SetCollisionResponseToAllChannels(ECR_Ignore);
			Box->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
			Box->RegisterComponent();
			Wall->SetActorLocation(FVector(640.0, 550.0, 50.0));
			Target.Arm->bDoCollisionTest = true;
		}

		void Step(double SourceStep = 0.0, double TargetStep = 0.0)
		{
			Source.Character->AddActorWorldOffset(FVector(0.0, SourceStep, 0.0));
			Target.Character->AddActorWorldOffset(FVector(0.0, TargetStep, 0.0));
			Source.Arm->TickComponent(FrameTime, LEVELTICK_All, &Source.Arm->PrimaryComponentTick);
			Target.Arm->TickComponent(FrameTime, LEVELTICK_All, &Target.Arm->PrimaryComponentTick);
			static_cast<APlayerCameraManager*>(Manager)->UpdateCamera(FrameTime);
		}

		UWorld* World = nullptr;
		APlayerController* Controller = nullptr;
		ARPGPlayerCameraManager* Manager = nullptr;
		FCameraPawn Source;
		FCameraPawn Target;
	};

	bool TestMovingHandoff(FAutomationTestBase& Test, bool bHasWall)
	{
		FFixture F;
		if (bHasWall) { F.PlaceWallBehindTarget(); }
		Test.TestTrue(TEXT("The opening camera follows the departing character"),
			F.Manager->GetCameraLocation().Equals(F.Source.Camera->GetComponentLocation(), 0.5));
		F.Target.Arm->TargetArmLength = 500.0f;
		F.Target.Camera->SetFieldOfView(75.0f);
		int32 Handoffs = 0;
		F.Manager->ActorCameraViewTransition(F.Target.Character, BlendFrames * FrameTime, nullptr, [&](FVector, FRotator Rotation)
		{
			++Handoffs;
			F.Controller->Possess(F.Target.Character);
			F.Controller->SetControlRotation(Rotation);
		});

		for (int32 Frame = 0; Frame < BlendFrames - 1; ++Frame)
		{
			F.Step(9.0, 7.0);
		}
		Test.TestTrue(TEXT("Possession stays on the departing character during the blend"), F.Controller->GetPawn() == F.Source.Character);
		Test.TestTrue(TEXT("The incoming pawn's gameplay view remains independent"),
			F.Target.Character->GetViewRotation().Equals(FRotator(0.0, 110.0, 0.0)));
		const FVector LastBlendedLocation = F.Manager->GetCameraLocation();

		F.Step(9.0, 7.0);
		const FVector HandoffLocation = F.Manager->GetCameraLocation();
		const FRotator HandoffRotation = F.Manager->GetCameraRotation();
		Test.TestEqual(TEXT("Possession transfers once at the configured duration"), Handoffs, 1);
		Test.TestEqual(TEXT("The incoming character takes over the view"), F.Controller->GetViewTarget(), static_cast<AActor*>(F.Target.Character));
		Test.TestTrue(TEXT("The handoff keeps the player's view rotation"), F.Controller->GetControlRotation().Equals(PlayerView));
		Test.TestEqual(TEXT("The current zoom carries over"), F.Target.Arm->TargetArmLength, F.Source.Arm->TargetArmLength);
		Test.TestTrue(TEXT("The handoff displays the incoming camera"), HandoffLocation.Equals(F.Target.Camera->GetComponentLocation(), 0.5));
		Test.TestEqual(TEXT("The handoff uses the incoming field of view"), F.Manager->GetFOVAngle(), 75.0f);
		Test.TestTrue(TEXT("The last blend step is close to the incoming camera's movement"),
			(HandoffLocation - LastBlendedLocation).Equals(FVector(0.0, 7.0, 0.0), 5.0));
		if (bHasWall)
		{
			Test.TestTrue(TEXT("The incoming arm is shortened by the wall"),
				FVector::Dist(HandoffLocation, F.Target.Arm->GetComponentLocation()) < 250.0);
		}

		F.Step(9.0, 7.0);
		const FVector FirstFollowStep = F.Manager->GetCameraLocation() - HandoffLocation;
		Test.TestTrue(FString::Printf(TEXT("The first follow step tracks the moving camera (%.2f cm)"), FirstFollowStep.Size()),
			FirstFollowStep.Equals(FVector(0.0, 7.0, 0.0), 0.5));
		Test.TestTrue(TEXT("The first follow step keeps the handoff orientation"), F.Manager->GetCameraRotation().Equals(HandoffRotation, 0.05));
		const FRotator NewPlayerView(PlayerView.Pitch, 15.0, PlayerView.Roll);
		F.Controller->SetControlRotation(NewPlayerView);
		F.Step(9.0, 7.0);
		Test.TestTrue(TEXT("Player camera input controls the new rig after handoff"), F.Manager->GetCameraRotation().Equals(NewPlayerView, 0.05));
		Test.TestEqual(TEXT("The completion callback is one-shot"), Handoffs, 1);
		return true;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGCameraMovingHandoffTest, "IronicRPG.RPGCore.Camera.MovingCharacterHandoff",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRPGCameraMovingHandoffTest::RunTest(const FString&)
{
	return RPGCameraTests::TestMovingHandoff(*this, false);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGCameraObstructedHandoffTest, "IronicRPG.RPGCore.Camera.MovingHandoffNearWall",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRPGCameraObstructedHandoffTest::RunTest(const FString&)
{
	return RPGCameraTests::TestMovingHandoff(*this, true);
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGCameraLostTargetTest, "IronicRPG.RPGCore.Camera.DestroyedHandoffTarget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRPGCameraLostTargetTest::RunTest(const FString&)
{
	using namespace RPGCameraTests;
	FFixture F;
	int32 Completions = 0;
	F.Manager->ActorCameraViewTransition(F.Target.Character, 0.5f, nullptr, [&](FVector, FRotator) { ++Completions; });
	F.Step();
	TestTrue(TEXT("The incoming pawn can be destroyed during the transition"), F.Target.Character->Destroy());

	APlayerCameraManager* Camera = F.Manager;
	Camera->UpdateCamera(FrameTime);
	Camera->UpdateCamera(FrameTime);
	TestEqual(TEXT("The caller can release input after losing the target"), Completions, 1);
	TestTrue(TEXT("The controller retains the departing pawn"), F.Controller->GetPawn() == F.Source.Character);
	TestTrue(TEXT("The camera returns to following the departing pawn"),
		Camera->GetCameraLocation().Equals(F.Source.Camera->GetComponentLocation(), 0.5));
	return true;
}

#endif
