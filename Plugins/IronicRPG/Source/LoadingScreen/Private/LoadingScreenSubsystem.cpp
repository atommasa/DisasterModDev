// Copyright Ironic Studio. All Rights Reserved.


#include "LoadingScreenSubsystem.h"
#include "Blueprint/UserWidget.h"
#include "Kismet/GameplayStatics.h"
#include "Engine/GameInstance.h"
#include "TimerManager.h"

#include "Widgets/WidgetBase.h"
#include "Components/UIControlComponent.h"

void ULoadingScreenSubsystem::StartLoadingScreen(bool bManualStop)
{
	if (bShuttingDown) { return; }
	++PresentationGeneration;
	PresentationRetains.Reset();
	FTSTicker::RemoveTicker(PresentationRetainTicker);
	PresentationRetainTicker.Reset();
	if (!bIsLoading) { RemovePresentation(); }
	UE_LOG(
		LogTemp,
		Display,
		TEXT("[LoadingScreen] Start requested. AlreadyLoading=%d"),
		bIsLoading);

	bCanStopLoading = false;
	bRequestedStop = false;
	LoadingScreenStartTime = FPlatformTime::Seconds();

	ClearMinimumDisplayTicker();

	if (bIsLoading)
	{
		UE_LOG(
			LogTemp,
			Display,
			TEXT("[LoadingScreen] Already visible; reset loading state."));

		return;
	}

	if (!LoadingScreenWidgetClass)
	{
		UE_LOG(
			LogTemp,
			Error,
			TEXT("[LoadingScreen] Cannot start: LoadingScreenWidgetClass is null."));

		return;
	}

	UGameViewportClient* ViewportClient = GetGameInstance()->GetGameViewportClient();

	if (!ViewportClient)
	{
		UE_LOG(
			LogTemp,
			Error,
			TEXT("[LoadingScreen] GameViewportClient is invalid.")
		);
		return;
	}

	LoadingScreenWidget = CreateWidget<UWidgetBase>(GetGameInstance(), LoadingScreenWidgetClass);

	if (!LoadingScreenWidget.IsValid())
	{
		UE_LOG(
			LogTemp,
			Error,
			TEXT("[LoadingScreen] Failed to create widget.")
		);
		return;
	}

	LoadingScreenViewportContent = LoadingScreenWidget->TakeWidget();

	if (!LoadingScreenViewportContent.IsValid())
	{
		UE_LOG(
			LogTemp,
			Error,
			TEXT("[LoadingScreen] Failed to create Slate widget.")
		);

		LoadingScreenWidget = nullptr;
		return;
	}

	ViewportClient->AddViewportWidgetContent(
		LoadingScreenViewportContent.ToSharedRef(),
		10000
	);

	bIsLoading = true;

	UGameplayStatics::SetGamePaused(this, true);

	if (ARPGPlayerController* PC = Cast<ARPGPlayerController>(UGameplayStatics::GetPlayerController(this, 0)))
	{
		SavedControlMode = PC->GetControlMode();
		PC->SetControlMode(ERPGControlMode::None);
	}

	UE_LOG(
		LogTemp,
		Display,
		TEXT("[LoadingScreen] Started. Minimum display time=%.2f"),
		MinimumLoadingScreenDisplayTime);
}

void ULoadingScreenSubsystem::StopLoadingScreen()
{
	UE_LOG(
		LogTemp,
		Display,
		TEXT("[LoadingScreen] Stop requested. IsLoading=%d CanStop=%d"),
		bIsLoading,
		bCanStopLoading);

	if (!bIsLoading)
	{
		return;
	}

	bRequestedStop = true;

	TryEndLoadingScreen();
}

void ULoadingScreenSubsystem::EndLoadingScreen()
{
	if (!bIsLoading)
	{
		return;
	}

	UE_LOG(LogTemp, Display, TEXT("[LoadingScreen] Loading work finished; preparing presentation handoff."));

	ClearMinimumDisplayTicker();

	const uint64 CompletedGeneration = PresentationGeneration;
	++StopNotificationDepth;
	bIsLoading = false;
	bCanStopLoading = true;
	bRequestedStop = false;
	LoadingScreenStartTime = 0.0;

	UGameplayStatics::SetGamePaused(this, false);

	if (ARPGPlayerController* PC = Cast<ARPGPlayerController>(UGameplayStatics::GetPlayerController(this, 0)))
	{
		PC->SetControlMode(SavedControlMode);
	}

	UE_LOG(
		LogTemp,
		Display,
		TEXT("[LoadingScreen] Broadcasting OnLoadingScreenStop."));

	if (CompletedGeneration == PresentationGeneration && !bIsLoading)
	{
		UpdatePresentationInput();
		if (CompletedGeneration == PresentationGeneration && !bIsLoading) { OnLoadingScreenStop.Broadcast(); }
	}
	--StopNotificationDepth;
	RefreshRetainedPresentation();
}

FSimpleDelegate ULoadingScreenSubsystem::RetainLoadingPresentation(UObject* Owner)
{
	if (bShuttingDown || !IsValid(Owner) || !IsPresentationVisible() || Owner->GetWorld() != GetWorld()) { return {}; }
	const FGuid Id = FGuid::NewGuid();
	PresentationRetains.Add(Id, Owner);
	if (!PresentationRetainTicker.IsValid())
	{
		PresentationRetainTicker = FTSTicker::GetCoreTicker().AddTicker(
			FTickerDelegate::CreateUObject(this, &ULoadingScreenSubsystem::TickPresentationRetains));
	}
	UpdatePresentationInput();
	return FSimpleDelegate::CreateUObject(this, &ULoadingScreenSubsystem::ReleaseLoadingPresentation, Id);
}

void ULoadingScreenSubsystem::ReleaseLoadingPresentation(FGuid RetainId)
{
	if (!PresentationRetains.Remove(RetainId)) { return; }
	RefreshRetainedPresentation();
}

void ULoadingScreenSubsystem::UpdatePresentationInput()
{
	if (bIsLoading || PresentationRetains.IsEmpty() || PresentationUI.IsValid()) { return; }
	auto* Player = UGameplayStatics::GetPlayerController(this, 0);
	auto* UI = Player ? Player->FindComponentByClass<UUIControlComponent>() : nullptr;
	if (UI)
	{
		PresentationUI = UI;
		if (!UI->RequestUIControl(this)) { PresentationUI.Reset(); }
	}
}

void ULoadingScreenSubsystem::RefreshRetainedPresentation()
{
	if (PresentationRetains.IsEmpty())
	{
		FTSTicker::RemoveTicker(PresentationRetainTicker);
		PresentationRetainTicker.Reset();
		if (!bIsLoading && StopNotificationDepth == 0) { RemovePresentation(); }
	}
}

void ULoadingScreenSubsystem::RemovePresentation()
{
	const auto Content = MoveTemp(LoadingScreenViewportContent);
	LoadingScreenWidget.Reset();
	const auto UI = PresentationUI;
	PresentationUI.Reset();
	if (Content.IsValid())
	{
		if (auto* Viewport = GetGameInstance()->GetGameViewportClient()) { Viewport->RemoveViewportWidgetContent(Content.ToSharedRef()); }
		UE_LOG(LogTemp, Display, TEXT("[LoadingScreen] Presentation cover removed."));
	}
	if (UI.IsValid()) { UI->ReleaseUIControl(this); }
}

bool ULoadingScreenSubsystem::TickPresentationRetains(float)
{
	for (auto It = PresentationRetains.CreateIterator(); It; ++It)
	{
		const auto* Actor = Cast<AActor>(It.Value().Get());
		if (!It.Value().IsValid() || (Actor && Actor->IsActorBeingDestroyed()) || It.Value()->GetWorld() != GetWorld()) { It.RemoveCurrent(); }
	}
	RefreshRetainedPresentation();
	return !PresentationRetains.IsEmpty();
}

void ULoadingScreenSubsystem::Deinitialize()
{
	bShuttingDown = true;
	bIsLoading = false;
	PresentationRetains.Reset();
	ClearMinimumDisplayTicker();
	FTSTicker::RemoveTicker(PresentationRetainTicker);
	PresentationRetainTicker.Reset();
	RemovePresentation();
	Super::Deinitialize();
}

void ULoadingScreenSubsystem::TryEndLoadingScreen()
{
	if (!bIsLoading || !bRequestedStop)
	{
		return;
	}

	const double CurrentTime = FPlatformTime::Seconds();
	const double ElapsedTime = CurrentTime - LoadingScreenStartTime;

	const double RemainingTime = FMath::Max(0.0, static_cast<double>(MinimumLoadingScreenDisplayTime) - ElapsedTime);

	if (RemainingTime <= 0.0)
	{
		bCanStopLoading = true;

		UE_LOG(
			LogTemp,
			Display,
			TEXT("[LoadingScreen] Minimum display time satisfied. Ending now."));

		EndLoadingScreen();
		return;
	}

	UE_LOG(
		LogTemp,
		Display,
		TEXT("[LoadingScreen] Waiting %.2f more seconds before ending."),
		RemainingTime);

	ClearMinimumDisplayTicker();

	const double EndTime = CurrentTime + RemainingTime;

	MinimumDisplayTickerHandle =
		FTSTicker::GetCoreTicker().AddTicker(
			FTickerDelegate::CreateWeakLambda(
				this,
				[this, EndTime](float DeltaTime)
				{
					if (!bIsLoading)
					{
						return false;
					}

					if (FPlatformTime::Seconds() < EndTime)
					{
						return true;
					}

					bCanStopLoading = true;

					UE_LOG(
						LogTemp,
						Display,
						TEXT("[LoadingScreen] Stop gate opened. RequestedStop=%d"),
						bRequestedStop);

					if (bRequestedStop)
					{
						EndLoadingScreen();
					}

					return false;
				}),
			0.0f);
}

void ULoadingScreenSubsystem::ClearMinimumDisplayTicker()
{
	if (MinimumDisplayTickerHandle.IsValid())
	{
		FTSTicker::GetCoreTicker().RemoveTicker(MinimumDisplayTickerHandle);

		MinimumDisplayTickerHandle.Reset();
	}
}
