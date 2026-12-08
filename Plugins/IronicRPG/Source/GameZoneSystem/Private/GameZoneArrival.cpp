// Copyright Ironic Studio. All Rights Reserved.

#include "GameZoneSubsystem.h"

#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "LoadingScreenSubsystem.h"
#include "SaveGameSubsystem.h"

void UGameZoneSubsystem::WatchArrivalReadiness()
{
	if (auto* Loading = GetGameInstance()->GetSubsystem<ULoadingScreenSubsystem>())
	{
		ReleaseArrivalPresentation = Loading->RetainLoadingPresentation(this);
		Loading->OnLoadingScreenStop.AddUniqueDynamic(this, &UGameZoneSubsystem::HandleArrivalLoadingStopped);
	}
	if (ArrivalSaveRequestId)
	{
		if (auto* Save = GetGameInstance()->GetSubsystem<USaveGameSubsystem>())
		{
			Save->OnSaveGameLoadCompleted.AddUObject(this, &UGameZoneSubsystem::TryPublishArrival);
			Save->OnSaveGameLoadFailed.AddUObject(this, &UGameZoneSubsystem::HandleArrivalSaveFailed);
		}
	}
	if (UWorld* World = ArrivalWorld.Get(); World && !World->HasBegunPlay())
	{
		World->OnWorldBeginPlay.AddUObject(this, &UGameZoneSubsystem::TryPublishArrival);
	}
}

void UGameZoneSubsystem::StopWatchingArrival()
{
	if (GEngine) { GEngine->OnTravelFailure().RemoveAll(this); }
	if (const auto* GameInstance = GetGameInstance())
	{
		if (auto* Loading = GameInstance->GetSubsystem<ULoadingScreenSubsystem>())
		{
			Loading->OnLoadingScreenStop.RemoveDynamic(this, &UGameZoneSubsystem::HandleArrivalLoadingStopped);
		}
		if (auto* Save = GameInstance->GetSubsystem<USaveGameSubsystem>())
		{
			Save->OnSaveGameLoadCompleted.RemoveAll(this);
			Save->OnSaveGameLoadFailed.RemoveAll(this);
		}
	}
	if (UWorld* World = ArrivalWorld.Get()) { World->OnWorldBeginPlay.RemoveAll(this); }
}

void UGameZoneSubsystem::ResetArrival()
{
	FSimpleDelegate Release = MoveTemp(ReleaseArrivalPresentation);
	StopWatchingArrival();
	PendingArrival = {};
	ReadyArrival = {};
	ArrivalWorld.Reset();
	ArrivalController.Reset();
	ArrivalPawn.Reset();
	ArrivalSaveRequestId = 0;
	PendingTravelMap.Reset();
	PendingEncounterLoad.Reset();
	EncounterLoadSource.Reset();
	Release.ExecuteIfBound();
}

void UGameZoneSubsystem::HandleArrivalLoadingStopped()
{
	TryPublishArrival();
}

void UGameZoneSubsystem::HandleArrivalSaveFailed(const FString&)
{
	TryPublishArrival();
}

void UGameZoneSubsystem::HandleArrivalTravelFailed(UWorld* World, ETravelFailure::Type, const FString& Diagnostic)
{
	if (bIsTravelling && World && World == GetWorld()) { FailZoneTravel(Diagnostic); }
}

void UGameZoneSubsystem::TryPublishArrival()
{
	if (!PendingArrival.ArrivalId.IsValid() || bIsTravelling) { return; }
	UWorld* World = ArrivalWorld.Get();
	auto* Controller = ArrivalController.Get();
	if (!World || World != GetWorld() || World->bIsTearingDown || !Controller || !Controller->IsLocalController() ||
		Controller->GetWorld() != World || !ArrivalPawn.IsValid() || Controller->GetPawn() != ArrivalPawn.Get())
	{
		ResetArrival();
		return;
	}
	if (ArrivalSaveRequestId)
	{
		const auto* Save = GetGameInstance()->GetSubsystem<USaveGameSubsystem>();
		if (!Save || !Save->IsCurrentLoadRequest(ArrivalSaveRequestId))
		{
			ResetArrival();
			return;
		}
		if (!Save->HasCompletedLoadRequest(ArrivalSaveRequestId)) { return; }
	}
	const auto* Loading = GetGameInstance()->GetSubsystem<ULoadingScreenSubsystem>();
	if (!World->HasBegunPlay() || (Loading && Loading->IsLoading())) { return; }

	// Commit before invoking listeners, which may start a new travel or read this arrival from BeginPlay.
	FSimpleDelegate Release = MoveTemp(ReleaseArrivalPresentation);
	StopWatchingArrival();
	ReadyArrival = PendingArrival;
	PendingArrival = {};
	const FGameZoneArrival Event = ReadyArrival;
	OnArrivalReady.Broadcast(Event, Controller);
	Release.ExecuteIfBound();
}

bool UGameZoneSubsystem::TryGetReadyArrival(FGameZoneArrival& Arrival, APlayerController*& PlayerController) const
{
	Arrival = {};
	PlayerController = nullptr;
	const UWorld* World = ArrivalWorld.Get();
	if (!ReadyArrival.ArrivalId.IsValid() || !World || World != GetWorld() || World->bIsTearingDown || !ArrivalPawn.IsValid()) { return false; }
	auto* Controller = ArrivalController.Get();
	if (!Controller || Controller->GetWorld() != World || Controller->GetPawn() != ArrivalPawn.Get()) { return false; }
	Arrival = ReadyArrival;
	PlayerController = Controller;
	return true;
}
