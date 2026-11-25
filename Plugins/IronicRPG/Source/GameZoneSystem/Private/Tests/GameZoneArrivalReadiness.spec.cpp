// Copyright Ironic Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "GameZoneSubsystem.h"
#include "Tests/GameZoneSubsystemTestTypes.h"

#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/GameplayStatics.h"
#include "LoadingScreenSubsystem.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Settings/SaveSystemSettings.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FGameZoneArrivalReadinessTest, "IronicRPG.GameZone.Arrival.ReadinessAndDeduplication",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FGameZoneArrivalReadinessTest::RunTest(const FString&)
{
	auto* Settings = GetMutableDefault<USaveSystemSettings>();
	const FString Prefix = FString(TEXT("ArrivalReadinessAutomation_")) + FGuid::NewGuid().ToString() + TEXT(".");
	TGuardValue<FString> SavePrefix(Settings->SaveSlotPrefix, Prefix);
	TStrongObjectPtr<UGameInstance> Game(NewObject<UGameInstance>(GEngine));
	Game->InitializeStandalone(TEXT("GameZoneArrivalAutomationWorld"));
	UWorld* World = Game->GetWorld();
	ON_SCOPE_EXIT
	{
		Game->Shutdown();
		World->DestroyWorld(false);
		GEngine->DestroyWorldContext(World);
		UGameplayStatics::DeleteGameInSlot(Prefix + Settings->MetaDataSaveSlotName, 0);
	};
	TStrongObjectPtr<UGameZoneSubsystem> Zone(NewObject<UGameZoneSubsystem>(Game.Get()));
	ON_SCOPE_EXIT { Zone->ResetArrival(); };
	TStrongObjectPtr<UGameZoneArrivalTestReceiver> Receiver(NewObject<UGameZoneArrivalTestReceiver>());
	Zone->OnArrivalReady.AddDynamic(Receiver.Get(), &UGameZoneArrivalTestReceiver::HandleArrival);
	auto* Loading = Game->GetSubsystem<ULoadingScreenSubsystem>();
	if (!TestNotNull(TEXT("LoadingScreen is available"), Loading)) { return false; }
	const auto* IsLoading = FindFProperty<FBoolProperty>(ULoadingScreenSubsystem::StaticClass(), TEXT("bIsLoading"));
	if (!TestNotNull(TEXT("Test can simulate the end of the viewport overlay"), IsLoading)) { return false; }

	auto* Controller = World->SpawnActor<APlayerController>();
	auto* Pawn = World->SpawnActor<APawn>();
	Controller->SetAsLocalPlayerController();
	Controller->Possess(Pawn);
	if (!TestEqual(TEXT("Player possession initialized"), Controller->GetPawn().Get(), Pawn)) { return false; }
	auto Prepare = [&](EGameZoneArrivalReason Reason)
	{
		Zone->ResetArrival();
		Zone->PendingArrival.ArrivalId = FGuid::NewGuid();
		Zone->PendingArrival.Reason = Reason;
		Zone->ArrivalWorld = World;
		Zone->ArrivalController = Controller;
		Zone->ArrivalPawn = Pawn;
	};
	Prepare(EGameZoneArrivalReason::NewGame);
	const FGuid ExpectedArrival = Zone->PendingArrival.ArrivalId;
	Zone->bIsTravelling = true;
	IsLoading->SetPropertyValue_InContainer(Loading, true);
	Zone->WatchArrivalReadiness();
	Loading->OnLoadingScreenStop.Broadcast();
	TestEqual(TEXT("A notification during travel cannot release the arrival"), Receiver->ReadyCount, 0);
	Zone->bIsTravelling = false;
	Zone->TryPublishArrival();
	TestEqual(TEXT("Travel completion alone cannot release a visible overlay"), Receiver->ReadyCount, 0);
	IsLoading->SetPropertyValue_InContainer(Loading, false);
	Loading->OnLoadingScreenStop.Broadcast();
	TestEqual(TEXT("Arrival waits for the destination's BeginPlay"), Receiver->ReadyCount, 0);
	World->SetBegunPlay(true);
	World->OnWorldBeginPlay.Broadcast();
	TestEqual(TEXT("Arrival emits exactly once after all conditions"), Receiver->ReadyCount, 1);
	TestEqual(TEXT("The event carries the accepted arrival ID"), Receiver->ArrivalId, ExpectedArrival);
	TestEqual(TEXT("The event carries the destination controller"), Receiver->Controller.Get(), Controller);
	FGameZoneArrival Ready;
	APlayerController* ReadyController = nullptr;
	TestTrue(TEXT("A late listener can read the ready arrival"), Zone->TryGetReadyArrival(Ready, ReadyController));
	TestEqual(TEXT("The explicit new-game reason is preserved"), Ready.Reason, EGameZoneArrivalReason::NewGame);
	Loading->OnLoadingScreenStop.Broadcast();
	Zone->TryPublishArrival();
	TestEqual(TEXT("Repeated signals cannot start the same arrival twice"), Receiver->ReadyCount, 1);

	Prepare(EGameZoneArrivalReason::Travel);
	TestFalse(TEXT("An accepted new travel clears the previous ready snapshot"), Zone->TryGetReadyArrival(Ready, ReadyController));
	Zone->TryPublishArrival();
	TestEqual(TEXT("Travel with no active loading screen can publish"), Receiver->ReadyCount, 2);

	Prepare(EGameZoneArrivalReason::LoadSave);
	Zone->ArrivalSaveRequestId = MAX_uint32;
	Zone->TryPublishArrival();
	TestEqual(TEXT("A stale save request cannot publish an arrival"), Receiver->ReadyCount, 2);
	TestFalse(TEXT("A stale save arrival cannot be replayed"), Zone->TryGetReadyArrival(Ready, ReadyController));

	Prepare(EGameZoneArrivalReason::Travel);
	Controller->UnPossess();
	Zone->TryPublishArrival();
	TestEqual(TEXT("Losing possession before readiness cancels the arrival"), Receiver->ReadyCount, 2);
	TestFalse(TEXT("An arrival without its possessed pawn cannot be replayed"), Zone->TryGetReadyArrival(Ready, ReadyController));
	World->SetBegunPlay(false);
	return true;
}

#endif
