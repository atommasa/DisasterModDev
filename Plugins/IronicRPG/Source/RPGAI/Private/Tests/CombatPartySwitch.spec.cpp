// Copyright Ironic Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Tests/AbilityUseTestTypes.h"
#include "Tests/CombatPartySwitchTestTypes.h"
#include "Tests/StateTreeAITestTypes.h"

#include "Camera/CameraComponent.h"
#include "Camera/RPGPlayerCameraManager.h"
#include "CharacterSubsystem.h"
#include "Characters/Attributes/RPGAttributeSet.h"
#include "Characters/CharacterControlComponent.h"
#include "Abilities/RPGAbilitySystemComponent.h"
#include "Components/BrushComponent.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "CoreGlobals.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/LocalPlayer.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/InputSettings.h"
#include "GameFramework/PlayerInput.h"
#include "GameFramework/WorldSettings.h"
#include "InputKeyEventArgs.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopedCVar.h"
#include "NavMesh/NavMeshBoundsVolume.h"
#include "NavigationSystem.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

namespace CombatPartySwitchTests
{
	constexpr float FrameTime = 1.0f / 60.0f;

	struct FFixture
	{
		explicit FFixture(FAutomationTestBase& Test, bool bCreateNavMesh = true, bool bPlaceWall = false)
			: Game(NewObject<UGameInstance>(GEngine)), Observer(NewObject<UCombatPartySwitchTestObserver>())
		{
			Game->InitializeStandalone(FName(*FGuid::NewGuid().ToString()));
			World = Game->GetWorld();
			World->CreateAISystem();
			World->GetWorldSettings()->DefaultGameMode = AGameModeBase::StaticClass();
			World->SetGameMode(FURL());
			Party = Game->GetSubsystem<UCharacterSubsystem>();
			if (!Test.TestNotNull(TEXT("The standalone world has a character subsystem"), Party)) { return; }

			FCharacterSaveModule Save;
			Save.PartyMembers = { FRPGId(FName(TEXT("TestSwitchA"))), FRPGId(FName(TEXT("TestSwitchB"))) };
			for (const FRPGId& Id : Save.PartyMembers) { Save.Roster.Add(Id).bUnlocked = true; }
			Party->LoadDataFrom(FInstancedStruct::Make(Save));

			A = SpawnCharacter(FVector(0.0, 0.0, 90.15));
			B = SpawnCharacter(FVector(400.0, 0.0, 90.15));
			AComponent = AddPartyComponent(*A);
			BComponent = AddPartyComponent(*B);
			AComponent->OnCombatPartySwitchPhaseChanged.AddDynamic(Observer.Get(), &UCombatPartySwitchTestObserver::ObservePhase);
			AComponent->OnCombatPartySwitchOpacityChanged.AddDynamic(Observer.Get(), &UCombatPartySwitchTestObserver::ObserveOpacity);
			AComponent->OnCombatPartySwitchFinished.AddDynamic(Observer.Get(), &UCombatPartySwitchTestObserver::ObserveFinish);
			AddCamera(*A, 90.0f);
			AddCamera(*B, 72.0f);

			Controller = World->SpawnActor<ARPGPlayerController>();
			Controller->Player = NewObject<ULocalPlayer>(GEngine);
			Controller->Player->PlayerController = Controller;

			UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
			if (!Test.TestNotNull(TEXT("The test floor mesh is available"), Cube)) { return; }
			AddBlockingMesh(*Cube, FVector(0.0, 0.0, -50.0), FVector(24.0, 24.0, 1.0));
			if (bPlaceWall) { AddBlockingMesh(*Cube, FVector(-225.0, -100.0, 80.0), FVector(0.9, 0.75, 1.6)); }

			World->InitializeActorsForPlay(FURL());
			World->BeginPlay();
			if (!Test.TestTrue(TEXT("The party components have entered play"), AComponent->HasBegunPlay() && BComponent->HasBegunPlay())) { return; }
			if (Controller->PlayerCameraManager) { Controller->PlayerCameraManager->Destroy(); }
			Camera = World->SpawnActor<ARPGPlayerCameraManager>();
			Controller->PlayerCameraManager = Camera;
			Camera->InitializeFor(Controller);

			A->SetCombatPartyTestIdentity(Save.PartyMembers[0]);
			B->SetCombatPartyTestIdentity(Save.PartyMembers[1]);
			if (!Test.TestTrue(TEXT("Both initialized actors attach to the committed roster"), Party->AttachPartyMemberInstance(A)
				&& Party->AttachPartyMemberInstance(B))) { return; }
			B->SetAIControl(true);
			Controller->SetControlMode(ERPGControlMode::Gameplay);
			Controller->PossessCharacter(A);
			Controller->SetViewTarget(A);
			Controller->SetControlRotation(FRotator(-10.0, 0.0, 0.0));
			World->GetSubsystem<UCombatSignalSubsystem>()->CombatParticipationProvider.BindLambda([](AActor*)
			{
				return FCombatParticipationInfo{ true, false, true };
			});
			Step(3);
			if (bCreateNavMesh && !BuildNavigation(Test)) { return; }
			static_cast<APlayerCameraManager*>(Camera)->UpdateCamera(FrameTime);
			if (!Test.TestTrue(TEXT("Both characters start on the collision floor"),
				A->GetCharacterMovement()->IsMovingOnGround() && B->GetCharacterMovement()->IsMovingOnGround())) { return; }
			bReady = Test.TestTrue(TEXT("A is the active party pawn"), Party->GetPlayerCharacter() == A && Controller->GetPawn() == A);
		}

		~FFixture()
		{
			World->EndPlay(EEndPlayReason::Quit);
			if (ULocalPlayer* Player = Game->GetFirstGamePlayer()) { Game->RemoveLocalPlayer(Player); }
			Game->Shutdown();
			World->DestroyWorld(false);
			GEngine->DestroyWorldContext(World);
		}

		bool BuildNavigation(FAutomationTestBase& Test)
		{
			auto* Navigation = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
			if (!Navigation)
			{
				FNavigationSystem::AddNavigationSystemToWorld(*World, FNavigationSystemRunMode::GameMode);
				Navigation = FNavigationSystem::GetCurrent<UNavigationSystemV1>(World);
			}
			if (!Test.TestNotNull(TEXT("The fixture has a navigation system"), Navigation)) { return false; }
			auto* Bounds = World->SpawnActor<ANavMeshBoundsVolume>();
			Bounds->GetBrushComponent()->Bounds = FBoxSphereBounds(FBox(FVector(-1000.0, -1000.0, -200.0), FVector(1000.0, 1000.0, 300.0)));
			Navigation->OnNavigationBoundsUpdated(Bounds);
			Navigation->RegisterNavigationInvoker(A, 1600.0f, 2000.0f);
			// Invoker tiles are scheduled on a world-time interval.
			Step(120);
			Navigation->Build();
			FNavLocation Location;
			return Test.TestTrue(TEXT("The real NavMesh covers the test floor"),
				Navigation->ProjectPointToNavigation(FVector::ZeroVector, Location, FVector(60.0, 60.0, 100.0)));
		}

		AStateTreeAITestCharacter* SpawnCharacter(const FVector& Location) const
		{
			FActorSpawnParameters Parameters;
			Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
			return World->SpawnActor<AStateTreeAITestCharacter>(Location, FRotator::ZeroRotator, Parameters);
		}

		AActor* AddBlockingMesh(UStaticMesh& Cube, const FVector& Location, const FVector& Scale) const
		{
			AActor* Actor = World->SpawnActor<AActor>();
			auto* Mesh = NewObject<UStaticMeshComponent>(Actor);
			Actor->AddInstanceComponent(Mesh);
			Actor->SetRootComponent(Mesh);
			Mesh->SetMobility(EComponentMobility::Static);
			Mesh->SetStaticMesh(&Cube);
			Mesh->SetCollisionProfileName(TEXT("BlockAll"));
			Mesh->SetWorldLocation(Location);
			Mesh->SetWorldScale3D(Scale);
			Mesh->RegisterComponent();
			return Actor;
		}

		static UPartyCollaborationComponent* AddPartyComponent(ABaseCharacter& Pawn)
		{
			auto* Component = NewObject<UPartyCollaborationComponent>(&Pawn);
			Pawn.AddInstanceComponent(Component);
			Component->RegisterComponent();
			return Component;
		}

		static void AddCamera(ABaseCharacter& Pawn, float FieldOfView)
		{
			auto* View = NewObject<UCameraComponent>(&Pawn);
			Pawn.AddInstanceComponent(View);
			View->SetupAttachment(Pawn.GetRootComponent());
			View->SetRelativeLocation(FVector(-300.0, 0.0, 130.0));
			View->SetFieldOfView(FieldOfView);
			View->RegisterComponent();
			View->Activate();
		}

		void Step(int32 Frames = 1) const
		{
			for (int32 Index = 0; Index < Frames; ++Index)
			{
				// UE queues each tick function once per engine frame.
				++GFrameCounter;
				World->Tick(LEVELTICK_All, FrameTime);
			}
		}

		TStrongObjectPtr<UGameInstance> Game;
		TStrongObjectPtr<UCombatPartySwitchTestObserver> Observer;
		UWorld* World = nullptr;
		UCharacterSubsystem* Party = nullptr;
		AStateTreeAITestCharacter* A = nullptr;
		AStateTreeAITestCharacter* B = nullptr;
		UPartyCollaborationComponent* AComponent = nullptr;
		UPartyCollaborationComponent* BComponent = nullptr;
		ARPGPlayerController* Controller = nullptr;
		ARPGPlayerCameraManager* Camera = nullptr;
		bool bReady = false;
	};
}

IMPLEMENT_COMPLEX_AUTOMATION_TEST(FDownedCombatPartySwitch, "IronicRPG.RPGAI.CombatPartySwitch.DownedHandoff",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
void FDownedCombatPartySwitch::GetTests(TArray<FString>& OutBeautifiedNames, TArray<FString>& OutTestCommands) const
{
	OutBeautifiedNames = { TEXT("SideEntry"), TEXT("NoNavigation") };
	OutTestCommands = OutBeautifiedNames;
}

bool FDownedCombatPartySwitch::RunTest(const FString& Parameters)
{
	using namespace CombatPartySwitchTests;
	const bool bSideEntry = Parameters == TEXT("SideEntry");
	FScopedCVar<int32> CommonUICheck(TEXT("CommonUI.Debug.CheckGameViewportClientValid"), 0);
	FFixture F(*this, bSideEntry);
	if (!F.bReady) { return false; }

	const FVector DeathLocation = F.A->GetActorLocation();
	const FVector OriginalAllyLocation = F.B->GetActorLocation();
	bool bSampledBeforeDeath = false;
	F.World->GetSubsystem<UCombatSignalSubsystem>()->CombatParticipationProvider.BindLambda([&](AActor* Actor)
	{
		if (Actor == F.A && !F.A->CombatComponent->IsDeathRequested())
		{
			bSampledBeforeDeath = true;
			return FCombatParticipationInfo{ true, false, true };
		}
		return FCombatParticipationInfo{};
	});
	F.A->CombatComponent->RequestDeath(FAttributeEventContext());
	TestTrue(TEXT("Combat membership is sampled before the death flag"), bSampledBeforeDeath);
	TestTrue(TEXT("A remains the controlled pawn in the lethal call"), F.Controller->GetPawn() == F.A);
	TestTrue(TEXT("Death stops A immediately"), F.A->GetCharacterMovement()->MovementMode == MOVE_None);
	F.Step(150);

	TestTrue(TEXT("The next living member takes control and becomes the party leader"), F.Controller->GetPawn() == F.B && F.Party->GetPlayerCharacter() == F.B);
	TestTrue(TEXT("A is still present and held at the lethal location"), F.A->GetActorLocation().Equals(DeathLocation, 0.01)
		&& F.A->GetCharacterMovement()->MovementMode == MOVE_None);
	if (bSideEntry)
	{
		TestTrue(TEXT("The normal switch presents both movement and commit"), F.Observer->Phases.Contains(ECombatPartySwitchPhase::Move)
			&& F.Observer->Phases.Contains(ECombatPartySwitchPhase::Committed));
		TestTrue(TEXT("Presentation exposes the reason independently of the normal mode"),
			F.Observer->LastReason == ECombatPartySwitchReason::ControlledCharacterDown && F.Observer->LastMode == ECombatPartySwitchMode::Normal);
		TestTrue(TEXT("The normal fade reaches zero and completes"), F.Observer->OpacitySamples.Contains(0.0f)
			&& F.Observer->Results.Contains(ECombatPartySwitchResult::Completed));
		TestTrue(TEXT("The published outgoing destination is the lethal location"), F.Observer->LastExit.Equals(DeathLocation, 0.01));
	}
	else
	{
		TestTrue(TEXT("Without a staging route, the teammate takes control at their own location"),
			F.Observer->Phases.IsEmpty() && F.B->GetActorLocation().Equals(OriginalAllyLocation, 0.01));
	}
	return true;
}

IMPLEMENT_COMPLEX_AUTOMATION_TEST(FPartySwitchHeldMovement, "IronicRPG.RPGAI.CombatPartySwitch.HeldMovement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
void FPartySwitchHeldMovement::GetTests(TArray<FString>& OutBeautifiedNames, TArray<FString>& OutTestCommands) const
{
	OutBeautifiedNames = { TEXT("Exploration"), TEXT("Combat"), TEXT("ExplorationChangeDirection"), TEXT("CombatChangeDirection"),
		TEXT("CombatCancelled"), TEXT("CombatFlushed") };
	OutTestCommands = OutBeautifiedNames;
}

bool FPartySwitchHeldMovement::RunTest(const FString& Parameters)
{
	using namespace CombatPartySwitchTests;
	const bool bCombat = Parameters.StartsWith(TEXT("Combat"));
	const bool bChangeDirection = Parameters.EndsWith(TEXT("ChangeDirection"));
	const bool bCancel = Parameters == TEXT("CombatCancelled");
	const bool bFlush = Parameters == TEXT("CombatFlushed");
	FScopedCVar<int32> CommonUICheck(TEXT("CommonUI.Debug.CheckGameViewportClientValid"), 0);
	FFixture F(*this, bCombat);
	if (!F.bReady) { return false; }

	auto* Move = LoadObject<UObject>(nullptr, TEXT("/Game/Inputs/Gameplay/IA_Move.IA_Move"));
	auto* Gameplay = LoadObject<UObject>(nullptr, TEXT("/Game/Inputs/Gameplay/IMC_GameplayInput.IMC_GameplayInput"));
	if (!TestNotNull(TEXT("The production movement action loads"), Move) || !TestNotNull(TEXT("The production gameplay mapping loads"), Gameplay))
	{
		return false;
	}
	ULocalPlayer* Player = F.Controller->GetLocalPlayer();
	F.Game->AddLocalPlayer(Player, FPlatformUserId::CreateFromInternalId(0));
	auto* InputClass = LoadClass<ULocalPlayerSubsystem>(nullptr, TEXT("/Script/EnhancedInput.EnhancedInputLocalPlayerSubsystem"));
	auto* Input = static_cast<UEnhancedInputLocalPlayerSubsystem*>(Player->GetSubsystemBase(InputClass));
	if (!TestNotNull(TEXT("The local player has Enhanced Input"), Input)) { return false; }
	auto* PlayerInput = NewObject<UPlayerInput>(F.Controller, UInputSettings::GetDefaultPlayerInputClass());
	F.Controller->PlayerInput = PlayerInput;
	F.Controller->InputComponent = NewObject<UInputComponent>(F.Controller, UInputSettings::GetDefaultInputComponentClass());
	F.Controller->InputComponent->RegisterComponent();
	auto* Control = NewObject<UCharacterControlComponent>(F.Controller);
	FindFProperty<FObjectProperty>(Control->GetClass(), TEXT("MoveAction"))->SetObjectPropertyValue_InContainer(Control, Move);
	FindFProperty<FObjectProperty>(Control->GetClass(), TEXT("InputMappingContext"))->SetObjectPropertyValue_InContainer(Control, Gameplay);
	F.Controller->AddInstanceComponent(Control);
	Control->RegisterComponent();

	FModifyContextOptions Immediate;
	Immediate.bForceImmediately = true;
	const auto ProcessInput = [&]
	{
		Input->RequestRebuildControlMappings(Immediate);
		Input->ControlMappingsRebuiltDelegate.Broadcast();
		PlayerInput->ProcessInputStack({ F.Controller->InputComponent }, FrameTime, false);
	};
	const auto SendKey = [&](FKey Key, EInputEvent Event)
	{
		F.Controller->InputKey(FInputKeyEventArgs::CreateSimulated(Key, Event, Event == IE_Released ? 0.0f : 1.0f));
	};
	const auto GetMove = [&] { return Control->GetMoveIntentDirection(0.0f); };
	const FKey Forward(TEXT("W"));
	const FKey Right(TEXT("D"));
	const FKey Backward(TEXT("S"));
	const FKey Left(TEXT("A"));
	const FKey Skill(TEXT("One"));
	const auto WorldDirection = [&](double X, double Y)
	{
		const FRotator Yaw(0.0, F.Controller->GetControlRotation().Yaw, 0.0);
		return Yaw.RotateVector(FVector(X, Y, 0.0).GetSafeNormal());
	};

	SendKey(Forward, IE_Pressed);
	SendKey(Right, IE_Pressed);
	SendKey(Skill, IE_Pressed);
	ProcessInput();
	if (!TestTrue(TEXT("W and D drive diagonal movement before switching"), GetMove().Equals(WorldDirection(1.0, 1.0), 0.01))) { return false; }
	TestTrue(TEXT("The skill key is also held before the switch"), F.Controller->IsInputKeyDown(Skill));

	FGuid Id;
	if (bCombat)
	{
		if (!TestEqual(TEXT("The combat switch starts"), F.AComponent->RequestCombatPartySwitch(F.B->GetId(), ECombatPartySwitchMode::Normal, Id),
			ECombatPartySwitchRequestResult::Accepted)) { return false; }
	}
	else
	{
		F.Party->SwitchPlayerCharacterById(F.B->GetId(), 0.2f);
	}
	ProcessInput();
	TestTrue(TEXT("Player movement is suspended during the switch"), GetMove().IsNearlyZero());
	if (bChangeDirection)
	{
		SendKey(Forward, IE_Released);
		SendKey(Right, IE_Released);
		SendKey(Backward, IE_Pressed);
		SendKey(Left, IE_Pressed);
		ProcessInput();
		TestTrue(TEXT("A direction change during the switch is still suspended"), GetMove().IsNearlyZero());
	}
	if (bFlush) { F.Controller->FlushPressedKeys(); }
	if (bCancel) { TestTrue(TEXT("The active switch can be cancelled"), F.AComponent->CancelCombatPartySwitch(Id)); }
	ABaseCharacter* ExpectedPawn = bCancel ? F.A : F.B;
	for (int32 Index = 0; Index < 180 && F.Controller->GetPawn() != ExpectedPawn; ++Index) { F.Step(); }
	if (!TestTrue(TEXT("The expected pawn has control after the switch"), F.Controller->GetPawn() == ExpectedPawn
		&& F.Party->GetPlayerCharacter() == ExpectedPawn))
	{
		return false;
	}

	ExpectedPawn->ConsumeMovementInputVector();
	ProcessInput();
	TestFalse(TEXT("A held skill key stays flushed"), F.Controller->IsInputKeyDown(Skill));
	if (bFlush)
	{
		TestTrue(TEXT("An unrelated flush discards the saved direction"), GetMove().IsNearlyZero());
		return true;
	}

	const double Sign = bChangeDirection ? -1.0 : 1.0;
	const FVector Direction = WorldDirection(Sign, Sign);
	TestTrue(TEXT("The held direction reaches the controlled pawn on the first gameplay input tick"),
		GetMove().Equals(Direction, 0.01) && FVector::DotProduct(ExpectedPawn->GetPendingMovementInputVector(), Direction) > 0.0);
	SendKey(bChangeDirection ? Backward : Forward, IE_Released);
	ProcessInput();
	TestTrue(TEXT("Releasing one key leaves the other axis active"), GetMove().Equals(WorldDirection(0.0, Sign), 0.01));
	SendKey(bChangeDirection ? Left : Right, IE_Released);
	ProcessInput();
	TestTrue(TEXT("Releasing both keys clears movement after the switch"), GetMove().IsNearlyZero());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCombatPartySwitchNormal, "IronicRPG.RPGAI.CombatPartySwitch.Normal",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCombatPartySwitchNormal::RunTest(const FString& Parameters)
{
	using namespace CombatPartySwitchTests;
	FFixture F(*this, true, true);
	if (!F.bReady) { return false; }
	const FVector Anchor = F.A->GetActorLocation();
	const FVector IncomingOriginalLocation = F.B->GetActorLocation();
	F.A->GetCharacterMovement()->MaxWalkSpeed = 75.0f;
	F.B->GetCharacterMovement()->MaxWalkSpeed = 90.0f;
	const FMinimalViewInfo StartingView = F.Camera->GetCameraCacheView();
	FGuid Id;
	if (!TestEqual(TEXT("An available teammate can be selected from the party combat group"),
		F.AComponent->RequestCombatPartySwitch(F.B->GetId(), ECombatPartySwitchMode::Normal, Id), ECombatPartySwitchRequestResult::Accepted))
	{
		return false;
	}
	TestEqual(TEXT("A uses the switch speed"), F.A->GetCharacterMovement()->GetMaxSpeed(), F.AComponent->CombatPartySwitchSettings.MoveSpeed);
	TestEqual(TEXT("B uses the switch speed"), F.B->GetCharacterMovement()->GetMaxSpeed(), F.AComponent->CombatPartySwitchSettings.MoveSpeed);
	TestEqual(TEXT("The outgoing base speed is available to gameplay systems"), F.A->GetCharacterMovement()->MaxWalkSpeed, 75.0f);
	TestEqual(TEXT("The incoming base speed is available to the AI exit task"), F.B->GetCharacterMovement()->MaxWalkSpeed, 90.0f);
	FGuid RepeatId;
	TestEqual(TEXT("A repeat request before possession is busy"),
		F.AComponent->RequestCombatPartySwitch(F.B->GetId(), ECombatPartySwitchMode::Normal, RepeatId), ECombatPartySwitchRequestResult::Busy);
	bool bViewWasFixed = true;
	for (int32 Index = 0; Index < 180 && F.Observer->Results.IsEmpty(); ++Index)
	{
		F.Step();
		const FMinimalViewInfo& View = F.Camera->GetCameraCacheView();
		bViewWasFixed &= View.Location.Equals(StartingView.Location, 0.05) && View.Rotation.Equals(StartingView.Rotation, 0.05)
			&& FMath::IsNearlyEqual(View.FOV, StartingView.FOV, 0.05f);
	}
	TestTrue(TEXT("The camera does not move during the switch or its handoff frame"), bViewWasFixed);
	TestTrue(TEXT("B fades out before the staging teleport"), F.Observer->LocationWhenFaded.Equals(IncomingOriginalLocation, 3.0));
	TestTrue(TEXT("The wall forces an adjustment to the preferred staging point"),
		FVector::Dist2D(F.Observer->StagingLocation, Anchor + FVector(-180.0, -100.0, 0.0)) > 8.0);
	TestTrue(TEXT("The request completes once"), F.Observer->Results == TArray<ECombatPartySwitchResult>{ ECombatPartySwitchResult::Completed });
	TestEqual(TEXT("A recovers its own speed"), F.A->GetCharacterMovement()->GetMaxSpeed(), 75.0f);
	TestEqual(TEXT("B recovers its own speed"), F.B->GetCharacterMovement()->GetMaxSpeed(), 90.0f);
	TestEqual(TEXT("Completion names the accepted request"), F.Observer->FinishedRequestId, Id);
	TestTrue(TEXT("B takes control and the party index agrees"), F.Controller->GetPawn() == F.B && F.Party->GetPlayerCharacter() == F.B);
	TestTrue(TEXT("B finishes at the original combat position"), FVector::Dist2D(F.B->GetActorLocation(), Anchor) <= 8.1);
	TestTrue(TEXT("A walks away from the original position"), FVector::Dist2D(F.A->GetActorLocation(), Anchor) > 100.0);
	TestEqual(TEXT("The new pawn cannot start a second request during the commit callback"), F.Observer->Reentry, ECombatPartySwitchRequestResult::Busy);
	TestTrue(TEXT("The old leader can still tick in the commit callback"), F.Observer->bOutgoingTickedAtCommit);
	TestEqual(TEXT("The old owner is now a follower"), F.AComponent->GetFollowRole(), EPartyFollowRole::Follower);
	TestFalse(TEXT("The follower stops ticking after cleanup"), F.AComponent->IsComponentTickEnabled());
	TestTrue(TEXT("Control and camera return to gameplay after cleanup"),
		!F.Controller->IsMoveInputIgnored() && !F.Controller->IsLookInputIgnored() && F.Controller->GetViewTarget() == F.B);
	F.Step(15);
	TestTrue(TEXT("The resumed view tracks B's camera"), FMath::IsNearlyEqual(F.Camera->GetFOVAngle(), 72.0f, 0.1f));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCombatPartySwitchCooldown, "IronicRPG.RPGAI.CombatPartySwitch.SharedCooldown",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCombatPartySwitchCooldown::RunTest(const FString& Parameters)
{
	using namespace CombatPartySwitchTests;
	using EMode = ECombatPartySwitchMode;
	using EResult = ECombatPartySwitchRequestResult;
	FFixture F(*this);
	if (!F.bReady) { return false; }
	FGuid Id;
	if (!TestEqual(TEXT("A starts the normal switch"), F.AComponent->RequestCombatPartySwitch(F.B->GetId(), EMode::Normal, Id), EResult::Accepted))
	{
		return false;
	}
	for (int32 Index = 0; Index < 180 && F.Observer->Results.IsEmpty(); ++Index) { F.Step(); }
	if (!TestTrue(TEXT("B now owns the player controller"), F.Controller->GetPawn() == F.B)) { return false; }

	const auto RequestFromB = [&](EMode Mode) { return F.BComponent->RequestCombatPartySwitch(F.A->GetId(), Mode, Id); };
	TestEqual(TEXT("B shares the cooldown after taking control"), RequestFromB(EMode::Normal), EResult::OnCooldown);
	TestFalse(TEXT("Cooldown rejection invalidates the request id"), Id.IsValid());
	if (!TestEqual(TEXT("Special can start during the normal cooldown"), RequestFromB(EMode::Special), EResult::Accepted)) { return false; }
	F.BComponent->CancelCombatPartySwitch(Id);
	F.Step(59);
	TestEqual(TEXT("Normal remains on cooldown just before one second"), RequestFromB(EMode::Normal), EResult::OnCooldown);
	F.Step(2);
	TestEqual(TEXT("Normal can start after one second despite repeated inputs"), RequestFromB(EMode::Normal), EResult::Accepted);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCombatPartySwitchEnemyTime, "IronicRPG.RPGAI.CombatPartySwitch.EnemyTimeAndPartyPassage",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCombatPartySwitchEnemyTime::RunTest(const FString& Parameters)
{
	CombatPartySwitchTests::FFixture F(*this);
	if (!F.bReady) { return false; }
	auto* Enemy = F.SpawnCharacter(FVector(700.0, 0.0, 90.15));
	auto* Ally = F.SpawnCharacter(FVector(850.0, 0.0, 90.15));
	F.A->SetTeamTag(FGameplayTag::RequestGameplayTag(TEXT("Team.Ally")));
	Ally->SetTeamTag(F.A->GetTeamTag());
	Enemy->SetTeamTag(FGameplayTag::RequestGameplayTag(TEXT("Team.Enemy")));
	Enemy->CustomTimeDilation = 0.8f;
	auto* Signals = F.World->GetSubsystem<UCombatSignalSubsystem>();
	Signals->CombatOpponentsProvider.BindLambda([&](AActor*) { return TArray<AActor*>{ Enemy, Ally }; });
	F.AComponent->CombatPartySwitchSettings.EnemyTimeScale = 0.25f;
	FGuid Id;
	const auto Request = [&]() { return F.AComponent->RequestCombatPartySwitch(F.B->GetId(), ECombatPartySwitchMode::Normal, Id); };
	if (!TestEqual(TEXT("First request starts"), Request(), ECombatPartySwitchRequestResult::Accepted)) { return false; }
	TestEqual(TEXT("The enemy slows relative to its original speed"), Enemy->CustomTimeDilation, 0.2f);
	TestEqual(TEXT("A friendly actor keeps its speed"), Ally->CustomTimeDilation, 1.0f);
	Signals->CombatOpponentsProvider.BindLambda([](AActor*) { return TArray<AActor*>(); });
	Signals->NotifyCombatContextChanged();
	F.Step();
	TestEqual(TEXT("Leaving combat restores enemy time"), Enemy->CustomTimeDilation, 0.8f);
	Signals->CombatOpponentsProvider.BindLambda([Enemy](AActor*) { return TArray<AActor*>{ Enemy }; });
	Signals->NotifyCombatContextChanged();
	F.Step();
	TestEqual(TEXT("Joining during the handoff slows the enemy"), Enemy->CustomTimeDilation, 0.2f);
	F.AComponent->CancelCombatPartySwitch(Id);
	TestEqual(TEXT("Cancelling restores the original enemy speed"), Enemy->CustomTimeDilation, 0.8f);
	if (!TestEqual(TEXT("Second request starts"), Request(), ECombatPartySwitchRequestResult::Accepted)) { return false; }
	F.Step(100);
	TestTrue(TEXT("The normal switch completes"), F.Controller->GetPawn() == F.B);
	TestEqual(TEXT("Completion restores the original enemy speed"), Enemy->CustomTimeDilation, 0.8f);
	const auto* A = F.A->GetCapsuleComponent();
	const auto* B = F.B->GetCapsuleComponent();
	TestTrue(TEXT("The new player and old player can pass each other after cleanup"),
		A->GetMoveIgnoreComponents().Contains(B) && B->GetMoveIgnoreComponents().Contains(A));
	TestFalse(TEXT("The new player can still collide with enemies"), B->GetMoveIgnoreComponents().Contains(Enemy->GetCapsuleComponent()));
	Signals->CombatOpponentsProvider.Unbind();
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCombatPartySwitchEntrySide, "IronicRPG.RPGAI.CombatPartySwitch.EntrySide",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCombatPartySwitchEntrySide::RunTest(const FString& Parameters)
{
	for (const double Side : { -1.0, 1.0 })
	{
		CombatPartySwitchTests::FFixture F(*this);
		if (!F.bReady) { return false; }
		const FRotator Facing(0.0, 90.0, 0.0);
		const FVector Origin = F.A->GetActorLocation();
		F.A->SetActorRotation(Facing);
		const FVector Delta = Facing.RotateVector(FVector(0.0, 400.0 * Side, 0.0));
		F.B->SetActorLocation(Origin + Delta);
		auto& Settings = F.AComponent->CombatPartySwitchSettings;
		Settings.IncomingStartOffset = FVector2D(-200.0, 115.0);
		Settings.OutgoingEndOffset = FVector2D(-160.0, 150.0);
		FGuid Id;
		if (!TestEqual(TEXT("The switch starts"), F.AComponent->RequestCombatPartySwitch(F.B->GetId(), ECombatPartySwitchMode::Normal, Id),
			ECombatPartySwitchRequestResult::Accepted)) { return false; }
		F.B->SetActorLocation(Origin - Delta);
		F.Step(100);
		const FVector Entry = Facing.UnrotateVector(F.Observer->StagingLocation - Origin);
		const FVector Exit = Facing.UnrotateVector(F.Observer->LastExit - Origin);
		TestTrue(TEXT("B stages on its original side with the authored distances"), FVector2D(Entry).Equals(FVector2D(-200.0, Side * 115.0), 1.0));
		TestTrue(TEXT("A exits on the opposite side"), FVector2D(Exit).Equals(FVector2D(-160.0, -Side * 150.0), 1.0));
		TestTrue(TEXT("B takes control"), F.Controller->GetPawn() == F.B);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCombatPartySwitchCorridor, "IronicRPG.RPGAI.CombatPartySwitch.Corridor",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCombatPartySwitchCorridor::RunTest(const FString& Parameters)
{
	using namespace CombatPartySwitchTests;
	FFixture F(*this);
	if (!F.bReady) { return false; }
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	for (const double Side : { -1.0, 1.0 })
	{
		F.AddBlockingMesh(*Cube, FVector(0.0, Side * 120.0, 80.0), FVector(6.0, 0.8, 1.6));
	}
	FGuid Id;
	if (!TestEqual(TEXT("A clear aisle allows a combat switch"), F.AComponent->RequestCombatPartySwitch(
		F.B->GetId(), ECombatPartySwitchMode::Normal, Id), ECombatPartySwitchRequestResult::Accepted)) { return false; }
	F.Step(150);
	TestTrue(TEXT("B takes control inside the aisle"), F.Controller->GetPawn() == F.B && F.Party->GetPlayerCharacter() == F.B);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCombatPartySwitchPassingBlocker, "IronicRPG.RPGAI.CombatPartySwitch.PassingBlocker",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCombatPartySwitchPassingBlocker::RunTest(const FString& Parameters)
{
	using namespace CombatPartySwitchTests;
	FFixture F(*this);
	if (!F.bReady) { return false; }
	FGuid Id;
	if (!TestEqual(TEXT("The switch starts with a free lane"), F.AComponent->RequestCombatPartySwitch(
		F.B->GetId(), ECombatPartySwitchMode::Normal, Id), ECombatPartySwitchRequestResult::Accepted)) { return false; }
	F.Step(9);
	UStaticMesh* Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	AActor* Obstacle = F.AddBlockingMesh(*Cube, FVector(-135.0, 125.0, 80.0), FVector(0.5, 0.5, 1.6));
	F.Step(12);
	TestTrue(TEXT("A briefly obstructed exit keeps the request alive"), F.Observer->Results.IsEmpty());
	Obstacle->Destroy();
	F.Step(120);
	TestTrue(TEXT("The same input completes once the exit clears"), F.Controller->GetPawn() == F.B && F.Party->GetPlayerCharacter() == F.B);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCombatPartySwitchOccupiedLane, "IronicRPG.RPGAI.CombatPartySwitch.OccupiedLane",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCombatPartySwitchOccupiedLane::RunTest(const FString& Parameters)
{
	using namespace CombatPartySwitchTests;
	enum class EBlockPosition { Exit, IncomingLane, OutgoingLane };
	for (const auto Position : { EBlockPosition::Exit, EBlockPosition::IncomingLane, EBlockPosition::OutgoingLane })
	{
		FFixture F(*this);
		if (!F.bReady) { return false; }
		const FVector Anchor = F.A->GetActorLocation();
		FGuid Id;
		if (!TestEqual(TEXT("The switch is accepted before a pawn enters the lane"), F.AComponent->RequestCombatPartySwitch(
			F.B->GetId(), ECombatPartySwitchMode::Normal, Id), ECombatPartySwitchRequestResult::Accepted)) { return false; }
		F.Step(9);
		const FVector Exit = Anchor + FVector(-135.0, 125.0, 0.0);
		const bool bBlockExit = Position == EBlockPosition::Exit;
		const FVector LaneEnd = Position == EBlockPosition::IncomingLane ? F.Observer->StagingLocation : Exit;
		const FVector ObstacleLocation = bBlockExit ? Exit : (Anchor + LaneEnd) * 0.5;
		const auto* CrossingCharacter = Position == EBlockPosition::OutgoingLane ? F.A : F.B;
		AStateTreeAITestCharacter* Blocker = F.SpawnCharacter(ObstacleLocation);
		Blocker->GetCharacterMovement()->DisableMovement();
		bool bCrossedPawn = false;
		for (int32 Frame = 0; Frame < 182 && F.Observer->Results.IsEmpty(); ++Frame)
		{
			F.Step();
			bCrossedPawn |= FVector::Dist2D(CrossingCharacter->GetActorLocation(), ObstacleLocation) < Blocker->GetCapsuleComponent()->GetScaledCapsuleRadius();
		}
		if (!bBlockExit) { TestTrue(TEXT("The moving character crosses the stationary pawn directly"), bCrossedPawn); }
		TestEqual(TEXT("A restores Pawn blocking after success"), F.A->GetCapsuleComponent()->GetCollisionResponseToChannel(ECC_Pawn), ECR_Block);
		TestEqual(TEXT("B restores Pawn blocking after success"), F.B->GetCapsuleComponent()->GetCollisionResponseToChannel(ECC_Pawn), ECR_Block);
		TestTrue(TEXT("Both characters finish the handoff with a stationary blocker"),
			F.Observer->Results == TArray<ECombatPartySwitchResult>{ ECombatPartySwitchResult::Completed }
			&& F.Controller->GetPawn() == F.B && F.Party->GetPlayerCharacter() == F.B);
		TestTrue(TEXT("The switch keeps the original handoff point when it is reachable"),
			FVector::Dist2D(F.B->GetActorLocation(), Anchor) <= F.AComponent->CombatPartySwitchSettings.ArrivalTolerance);
		TestTrue(TEXT("Recovery does not move the blocking pawn"), Blocker->GetActorLocation().Equals(ObstacleLocation, 1.0));
		if (bBlockExit)
		{
			const double Clearance = Blocker->GetCapsuleComponent()->GetScaledCapsuleRadius() + F.A->GetCapsuleComponent()->GetScaledCapsuleRadius();
			const double Distance = FVector::Dist2D(F.A->GetActorLocation(), ObstacleLocation);
			TestTrue(TEXT("A restores blocking with space around it"), Distance >= Clearance + 4.0);
			TestTrue(TEXT("A stays near the configured exit"), Distance < Clearance + 40.0);
		}
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCombatPartySwitchOccupiedExit, "IronicRPG.RPGAI.CombatPartySwitch.OccupiedExit",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCombatPartySwitchOccupiedExit::RunTest(const FString& Parameters)
{
	CombatPartySwitchTests::FFixture F(*this);
	if (!F.bReady) { return false; }
	const FVector Anchor = F.A->GetActorLocation();
	const FVector Ideal = Anchor + FVector(-135.0, 125.0, 0.0);
	auto* Occupant = F.SpawnCharacter(Ideal);
	Occupant->GetCharacterMovement()->DisableMovement();
	F.A->GetCapsuleComponent()->IgnoreActorWhenMoving(Occupant, true);
	FGuid Id;
	if (!TestEqual(TEXT("An occupied preferred exit still allows the request"), F.AComponent->RequestCombatPartySwitch(
		F.B->GetId(), ECombatPartySwitchMode::Normal, Id), ECombatPartySwitchRequestResult::Accepted)) { return false; }
	const double InitialOffset = FVector::Dist2D(F.Observer->LastExit, Ideal);
	TestTrue(TEXT("Placement picks a close clear exit before movement begins"), InitialOffset >= 80.0 && InitialOffset <= 102.0);
	F.Step(16);
	// Simulate a pawn stepping into A just before cancellation and collision restoration.
	const FVector AtCancel = F.A->GetActorLocation();
	Occupant->SetActorLocation(AtCancel, false, nullptr, ETeleportType::TeleportPhysics);
	TestTrue(TEXT("Cancellation is handled during the switch"), F.AComponent->CancelCombatPartySwitch(Id));
	const double Distance = FVector::Dist2D(F.A->GetActorLocation(), AtCancel);
	const double Clearance = F.A->GetCapsuleComponent()->GetScaledCapsuleRadius() + Occupant->GetCapsuleComponent()->GetScaledCapsuleRadius();
	TestTrue(TEXT("Fallback restores collision in a clear nearby spot even for a movement-ignored actor"), Distance >= Clearance && Distance < Clearance + 40.0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCombatPartySwitchInterruptCast, "IronicRPG.RPGAI.CombatPartySwitch.InterruptIncomingCast",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCombatPartySwitchInterruptCast::RunTest(const FString& Parameters)
{
	CombatPartySwitchTests::FFixture F(*this);
	if (!F.bReady) { return false; }
	auto* ASC = F.B->AbilitySystemComponent.Get();
	ASC->InitAbilityActorInfo(F.B, F.B);
	const auto Handle = ASC->GiveAbility(FGameplayAbilitySpec(UAbilityUseTestAbility::StaticClass(), 1));
	auto* Ability = CastChecked<UAbilityUseTestAbility>(ASC->FindAbilitySpecFromHandle(Handle)->GetPrimaryInstance());
	Ability->InitAbilityFrom(NewObject<UAbilityAsset>(Ability));
	if (!TestTrue(TEXT("B is actively casting"), ASC->TryActivateAbility(Handle) && Ability->IsActive())) { return false; }
	Ability->SetCanBeCanceled(false);
	TestEqual(TEXT("The cast owns B's movement lock"), F.B->GetCharacterMovement()->MovementMode.GetValue(), MOVE_None);
	FGuid Id;
	TestEqual(TEXT("The switch takes priority over the cast"), F.AComponent->RequestCombatPartySwitch(
		F.B->GetId(), ECombatPartySwitchMode::Normal, Id), ECombatPartySwitchRequestResult::Accepted);
	TestFalse(TEXT("B's cast has ended"), Ability->IsActive());
	F.Step(150);
	TestTrue(TEXT("B takes control after releasing the movement lock"), F.Controller->GetPawn() == F.B);
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCombatPartySwitchInterrupted, "IronicRPG.RPGAI.CombatPartySwitch.Interrupted",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCombatPartySwitchInterrupted::RunTest(const FString& Parameters)
{
	using namespace CombatPartySwitchTests;
	FFixture F(*this);
	if (!F.bReady) { return false; }
	FGuid Id;
	F.B->GetCapsuleComponent()->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
	const FName OriginalProfile = F.A->GetCapsuleComponent()->GetCollisionProfileName();
	if (!TestEqual(TEXT("The request starts before the hit"),
		F.AComponent->RequestCombatPartySwitch(F.B->GetId(), ECombatPartySwitchMode::Normal, Id), ECombatPartySwitchRequestResult::Accepted))
	{
		return false;
	}
	TestEqual(TEXT("Outgoing capsule ignores Pawn during the switch"), F.A->GetCapsuleComponent()->GetCollisionResponseToChannel(ECC_Pawn), ECR_Ignore);
	TestEqual(TEXT("Incoming capsule ignores Pawn during the switch"), F.B->GetCapsuleComponent()->GetCollisionResponseToChannel(ECC_Pawn), ECR_Ignore);
	F.Step(4);
	TestTrue(TEXT("B is already fading"), !F.Observer->OpacitySamples.IsEmpty() && F.Observer->OpacitySamples.Last() < 1.0f);
	const FGameplayTag HitReact = FGameplayTag::RequestGameplayTag(TEXT("Character.State.HitReact"));
	F.B->AbilitySystemComponent->AddLooseGameplayTag(HitReact);
	F.Step();
	TestTrue(TEXT("A hit interrupts the prepared switch once"),
		F.Observer->Results == TArray<ECombatPartySwitchResult>{ ECombatPartySwitchResult::Interrupted });
	TestTrue(TEXT("A keeps the pawn, roster index, and camera"),
		F.Controller->GetPawn() == F.A && F.Party->GetPlayerCharacter() == F.A && F.Controller->GetViewTarget() == F.A);
	TestTrue(TEXT("The fade, movement, and input restrictions are restored"), !F.Controller->IsMoveInputIgnored() && !F.Controller->IsLookInputIgnored()
		&& !F.AComponent->IsCombatPartySwitchParticipant() && !F.BComponent->IsCombatPartySwitchParticipant() && F.Observer->OpacitySamples.Last() == 1.0f);
	F.B->AbilitySystemComponent->RemoveLooseGameplayTag(HitReact);
	TestEqual(TEXT("Interrupted A restores Block"), F.A->GetCapsuleComponent()->GetCollisionResponseToChannel(ECC_Pawn), ECR_Block);
	TestEqual(TEXT("Interrupted A restores its collision profile"), F.A->GetCapsuleComponent()->GetCollisionProfileName(), OriginalProfile);
	TestEqual(TEXT("Interrupted B restores Overlap"), F.B->GetCapsuleComponent()->GetCollisionResponseToChannel(ECC_Pawn), ECR_Overlap);
	FGuid NextId;
	TestEqual(TEXT("After clearing the hit the same controller can retry"),
		F.AComponent->RequestCombatPartySwitch(F.B->GetId(), ECombatPartySwitchMode::Normal, NextId), ECombatPartySwitchRequestResult::Accepted);
	TestFalse(TEXT("A late cancel cannot touch the new request"), F.AComponent->CancelCombatPartySwitch(Id));
	TestTrue(TEXT("The accepted request can be cancelled explicitly"), F.AComponent->CancelCombatPartySwitch(NextId));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCombatPartySwitchNoPlacement, "IronicRPG.RPGAI.CombatPartySwitch.NoPlacement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCombatPartySwitchNoPlacement::RunTest(const FString& Parameters)
{
	CombatPartySwitchTests::FFixture F(*this, false);
	if (!F.bReady) { return false; }
	FGuid Id;
	const FVector Location = F.B->GetActorLocation();
	const auto Result = F.AComponent->RequestCombatPartySwitch(F.B->GetId(), ECombatPartySwitchMode::Normal, Id);
	TestEqual(TEXT("Missing navigation rejects the request before presentation"),
		UEnum::GetValueAsString(Result), UEnum::GetValueAsString(ECombatPartySwitchRequestResult::NoValidPlacement));
	TestFalse(TEXT("The rejection has no request id"), Id.IsValid());
	TestTrue(TEXT("The rejected request keeps pawn, camera, and position"), F.Controller->GetPawn() == F.A && F.Controller->GetViewTarget() == F.A
		&& F.B->GetActorLocation() == Location && !F.Controller->IsMoveInputIgnored() && F.Observer->Phases.IsEmpty());
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCombatPartySwitchSpecial, "IronicRPG.RPGAI.CombatPartySwitch.SpecialPresentation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCombatPartySwitchSpecial::RunTest(const FString& Parameters)
{
	using namespace CombatPartySwitchTests;
	FFixture F(*this);
	if (!F.bReady) { return false; }
	FGuid Id;
	if (!TestEqual(TEXT("The special mode uses the same validated request"),
		F.AComponent->RequestCombatPartySwitch(F.B->GetId(), ECombatPartySwitchMode::Special, Id), ECombatPartySwitchRequestResult::Accepted))
	{
		return false;
	}
	F.Step(90);
	TestTrue(TEXT("Arrival waits for a special presentation marker"), F.Controller->GetPawn() == F.A
		&& F.Observer->Phases.Contains(ECombatPartySwitchPhase::AwaitingPresentation) && F.Observer->Results.IsEmpty());
	TestFalse(TEXT("A stale marker is rejected"), F.AComponent->NotifyCombatPartySwitchPresentationReady(FGuid::NewGuid()));
	TestTrue(TEXT("The matching presentation marker releases the handoff"), F.AComponent->NotifyCombatPartySwitchPresentationReady(Id));
	F.Step(3);
	TestTrue(TEXT("Special mode finishes once"), F.Observer->Results == TArray<ECombatPartySwitchResult>{ ECombatPartySwitchResult::Completed });
	TestTrue(TEXT("The special request transfers to the correct pawn"), F.Controller->GetPawn() == F.B);
	TestEqual(TEXT("A completed special does not start a normal cooldown"),
		F.BComponent->RequestCombatPartySwitch(F.A->GetId(), ECombatPartySwitchMode::Normal, Id), ECombatPartySwitchRequestResult::Accepted);
	return true;
}

#endif
