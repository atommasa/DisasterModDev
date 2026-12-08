// Copyright Ironic Studio. All Rights Reserved.

#include "RPGGameMode.h"

#include "Camera/PlayerCameraManager.h"
#include "Characters/Components/CombatComponent.h"
#include "Components/UIControlComponent.h"
#include "Containers/Ticker.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameMapsSettings.h"
#include "GameOverTravelSubsystem.h"
#include "Misc/PackageName.h"
#include "UI/RPGGameOverMenu.h"

#define LOCTEXT_NAMESPACE "GameOver"

namespace
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_GameOverReason, "GameOver.Reason");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_PartyWipe, "GameOver.Reason.PartyWipe");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_GameOverMenu, "Menu.State.GameOver");
	constexpr float RecoveryFadeSeconds = 0.2f;

	FString GetTitleMapPackage()
	{
		return FPackageName::ObjectPathToPackageName(UGameMapsSettings::GetGameDefaultMap());
	}
}

void ARPGGameMode::StartGameOverTracking()
{
	CharacterSubsystem->OnPartyConstructed.AddUObject(this, &ARPGGameMode::RefreshGameOverParty);
	CharacterSubsystem->OnPartyReady.AddUniqueDynamic(this, &ARPGGameMode::RefreshGameOverParty);
	if (GEngine) { GEngine->OnTravelFailure().AddUObject(this, &ARPGGameMode::HandleGameOverTravelFailure); }
	AdoptGameOverRetry();
	RefreshGameOverParty();
}

void ARPGGameMode::StopGameOverTracking()
{
	if (GEngine) { GEngine->OnTravelFailure().RemoveAll(this); }
	if (CharacterSubsystem)
	{
		CharacterSubsystem->OnPartyConstructed.RemoveAll(this);
		CharacterSubsystem->OnPartyReady.RemoveAll(this);
	}
	UnbindGameOverParty();
	StopWaitingForDeath();
	FTSTicker::RemoveTicker(GameOverTicker);
	GameOverTicker.Reset();
	if (UUIControlComponent* UI = GameOverControl.Get())
	{
		if (GameOverPhase == EGameOverPhase::LoadingSave)
		{
			// Seamless travel can preserve this controller. The destination releases the same lock.
			UI->SetExclusiveMenuInputEnabled(GameOverRequestId, false);
			UI->HideExclusiveMenu(GameOverRequestId);
		}
		else
		{
			UI->EndExclusiveMenu(GameOverRequestId, ERPGControlMode::None);
		}
	}
}

void ARPGGameMode::UnbindGameOverParty()
{
	for (const auto& Entry : PartyCombatHandles)
	{
		if (UCombatComponent* Combat = Entry.Key.Get()) { Combat->OnCombatAvailabilityChanged.Remove(Entry.Value); }
	}
	PartyCombatHandles.Reset();
}

void ARPGGameMode::RefreshGameOverParty()
{
	UnbindGameOverParty();
	for (FRPGId MemberId : CharacterSubsystem->GetPartyMembers())
	{
		if (UCombatComponent* Combat = FindReadyPartyCombat(MemberId))
		{
			if (PartyCombatHandles.Contains(Combat)) { continue; }
			const FDelegateHandle Handle = Combat->OnCombatAvailabilityChanged.AddWeakLambda(this, [this, Source = TWeakObjectPtr(Combat)]
			{
				EvaluatePartyWipe(Source.Get());
			});
			PartyCombatHandles.Add(Combat, Handle);
		}
	}
	EvaluatePartyWipe(nullptr);
}

UCombatComponent* ARPGGameMode::FindReadyPartyCombat(FRPGId MemberId) const
{
	const ABaseCharacter* Member = CharacterSubsystem->GetPartyMemberInstanceById(MemberId);
	if (!IsValid(Member) || Member->GetWorld() != GetWorld() || !Member->IsCharacterDataInitialized() ||
		!CharacterSubsystem->IsCommittedPartyInstance(Member))
	{
		return nullptr;
	}
	UCombatComponent* Combat = Member->CombatComponent;
	return IsValid(Combat) && Combat->IsRegistered() ? Combat : nullptr;
}

void ARPGGameMode::EvaluatePartyWipe(UCombatComponent* ChangedCombat)
{
	if (IsGameOverActive() || CharacterSubsystem->IsPartyUpdateInProgress() || SaveSubsystem->IsLoadingGame() || GameZoneSubsystem->IsTravelling())
	{
		return;
	}

	const TArray<FRPGId> Members = CharacterSubsystem->GetPartyMembers();
	if (Members.IsEmpty()) { return; }

	UCombatComponent* FinalDeath = nullptr;
	for (FRPGId MemberId : Members)
	{
		UCombatComponent* Combat = FindReadyPartyCombat(MemberId);
		if (!Combat || !Combat->IsCharacterDown()) { return; }

		if (Combat->IsDeathPresentationPending() && (Combat == ChangedCombat || !FinalDeath)) { FinalDeath = Combat; }
	}
	StartGameOver(TAG_PartyWipe, FinalDeath != nullptr, FinalDeath);
}

bool ARPGGameMode::HasLivingPartyMember() const
{
	for (FRPGId MemberId : CharacterSubsystem->GetPartyMembers())
	{
		const UCombatComponent* Combat = FindReadyPartyCombat(MemberId);
		if (Combat && !Combat->IsCharacterDown()) { return true; }
	}
	return false;
}

FGuid ARPGGameMode::RequestGameOver(FGameplayTag Reason, bool bWaitForPresentation)
{
	return StartGameOver(Reason, bWaitForPresentation, nullptr);
}

FGuid ARPGGameMode::StartGameOver(FGameplayTag Reason, bool bWaitForPresentation, UCombatComponent* FinalDeath)
{
	UWorld* World = GetWorld();
	if (IsGameOverActive() || !Reason.MatchesTag(TAG_GameOverReason) || Reason == TAG_GameOverReason || !World || World->bIsTearingDown ||
		World->GetNetMode() == NM_DedicatedServer || UWorld::RemovePIEPrefix(World->GetOutermost()->GetName()) == GetTitleMapPackage())
	{
		return {};
	}

	GameOverRequestId = FGuid::NewGuid();
	GameOverReason = Reason;
	GameOverPhase = EGameOverPhase::WaitingForPresentation;
	GameOverDeadline = FPlatformTime::Seconds() + GameOverPresentationTimeout;
	if (FinalDeath)
	{
		FinalDeathSource = FinalDeath;
		FinalDeathRequestId = FinalDeath->GetDeathPresentationId();
		FinalDeathHandle = FinalDeath->OnDeathPresentationReady.AddUObject(this, &ARPGGameMode::HandleDeathPresentation);
	}

	AcquireGameOverControl();
	RefreshPlayerActionAvailability();
	StartGameOverTicker();
	if (!bWaitForPresentation) { ScheduleGameOverMenu(true); }
	return GameOverRequestId;
}

bool ARPGGameMode::CompleteGameOverPresentation(FGuid RequestId)
{
	if (GameOverPhase != EGameOverPhase::WaitingForPresentation || !RequestId.IsValid() || RequestId != GameOverRequestId ||
		FinalDeathRequestId.IsValid() || GameOverMenuTime != 0.0)
	{
		return false;
	}
	ScheduleGameOverMenu(true);
	return true;
}

void ARPGGameMode::HandleDeathPresentation(FGuid DeathRequestId, bool bPresented)
{
	if (GameOverPhase == EGameOverPhase::WaitingForPresentation && DeathRequestId == FinalDeathRequestId && GameOverMenuTime == 0.0)
	{
		ScheduleGameOverMenu(bPresented);
	}
}

void ARPGGameMode::ScheduleGameOverMenu(bool bPresented)
{
	GameOverMenuTime = FPlatformTime::Seconds();
	if (bPresented) { return; }

	GameOverMenuTime += RecoveryFadeSeconds;
	if (APlayerController* Player = UGameplayStatics::GetPlayerController(this, 0); Player && Player->PlayerCameraManager)
	{
		GameOverFadeCamera = Player->PlayerCameraManager;
		Player->PlayerCameraManager->StartCameraFade(0.f, 1.f, RecoveryFadeSeconds, FLinearColor::Black, false, true);
	}
}

void ARPGGameMode::StopWaitingForDeath()
{
	if (UCombatComponent* Combat = FinalDeathSource.Get()) { Combat->OnDeathPresentationReady.Remove(FinalDeathHandle); }
	FinalDeathSource.Reset();
	FinalDeathHandle.Reset();
	FinalDeathRequestId.Invalidate();
	GameOverMenuTime = 0.0;
	if (APlayerCameraManager* Camera = GameOverFadeCamera.Get()) { Camera->StopCameraFade(); }
	GameOverFadeCamera.Reset();
}

void ARPGGameMode::StartGameOverTicker()
{
	if (!GameOverTicker.IsValid())
	{
		GameOverTicker = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateUObject(this, &ARPGGameMode::UpdateGameOver), 0.025f);
	}
}

bool ARPGGameMode::UpdateGameOver(float DeltaTime)
{
	if (!IsGameOverActive() || !GetWorld() || GetWorld()->bIsTearingDown)
	{
		GameOverTicker.Reset();
		return false;
	}

	const bool bHasUI = AcquireGameOverControl();
	if (GameOverPhase == EGameOverPhase::WaitingForPresentation)
	{
		if (GameOverReason == TAG_PartyWipe && HasLivingPartyMember())
		{
			GameOverTicker.Reset();
			ResetGameOver();
			return false;
		}

		const double Now = FPlatformTime::Seconds();
		if (GameOverMenuTime == 0.0 && (Now >= GameOverDeadline || (FinalDeathRequestId.IsValid() && !FinalDeathSource.IsValid())))
		{
			ScheduleGameOverMenu(false);
		}
		if (bHasUI && GameOverMenuTime != 0.0 && Now >= GameOverMenuTime)
		{
			GameOverPhase = EGameOverPhase::Choosing;
			StopWaitingForDeath();
		}
	}
	if (GameOverPhase == EGameOverPhase::LoadingSave)
	{
		const FGameOverRetry& Retry = GetGameOverTravelSubsystem()->GetRetry();
		if (Retry.RequestId != GameOverRequestId || Retry.LoadOperationId != SaveSubsystem->GetLoadOperationId())
		{
			RecoverGameOverMenu(LOCTEXT("RestoreCancelled", "The save restore was cancelled."));
		}
		else if (Retry.Failure.IsSet())
		{
			const FText Diagnostic = Retry.Failure.GetValue();
			RecoverGameOverMenu(Diagnostic.IsEmpty() ? LOCTEXT("RestoreFailed", "Could not continue from the latest save.") : Diagnostic);
		}
		else
		{
			FGameZoneArrival Arrival;
			APlayerController* Player = nullptr;
			if (GameZoneSubsystem->TryGetReadyArrival(Arrival, Player)) { CompleteGameOverRetry(Arrival, Player); }
		}
	}
	if (GameOverPhase == EGameOverPhase::Choosing && bHasUI)
	{
		if (!GameOverMenu.IsValid()) { ShowGameOverMenu(); }
		else if (bGameOverSaveBusy != SaveSubsystem->IsSaveOrLoadInProgress()) { RefreshGameOverMenu(true); }
	}
	return IsGameOverActive();
}

bool ARPGGameMode::AcquireGameOverControl()
{
	auto* Player = Cast<ARPGPlayerController>(UGameplayStatics::GetPlayerController(this, 0));
	auto* UI = Player ? Player->FindComponentByClass<UUIControlComponent>() : nullptr;
	if (!UI) { return false; }
	if (GameOverControl.Get() == UI) { return true; }
	if (UUIControlComponent* Previous = GameOverControl.Get()) { Previous->EndExclusiveMenu(GameOverRequestId, ERPGControlMode::None); }
	if (!UI->BeginExclusiveMenu(GameOverRequestId, TAG_GameOverMenu)) { return false; }

	GameOverControl = UI;
	GameOverMenu.Reset();
	const FGameplayTag QCITag = FGameplayTag::RequestGameplayTag(TEXT("Menu.State.SelectQCI"), false);
	const bool bWasSelectingQCI = QCITag.IsValid() && UI->HasUIControlTag(QCITag);
	UI->CloseAllWidgetsInLayer(ERPGUILayer::System);
	UI->CloseAllMenus();
	if (bWasSelectingQCI)
	{
		UI->RemoveUIControlTag(QCITag);
		UI->ReleaseUIControl(Player);
		UGameplayStatics::SetGamePaused(this, false);
	}
	return true;
}

void ARPGGameMode::ShowGameOverMenu()
{
	if (UUIControlComponent* UI = GameOverControl.Get())
	{
		FRPGUIOpenArgs Args;
		Args.ContextTag = GameOverReason;
		GameOverMenu = Cast<URPGGameOverMenu>(UI->PushExclusiveMenu(GameOverRequestId, GameOverWidgetClass, Args));
		if (GameOverMenu.IsValid())
		{
			RefreshGameOverMenu(true);
			UI->SetExclusiveMenuInputEnabled(GameOverRequestId, true);
		}
	}
}

void ARPGGameMode::RefreshGameOverMenu(bool bRefreshSlot)
{
	bGameOverSaveBusy = SaveSubsystem->IsSaveOrLoadInProgress();
	if (bRefreshSlot && !bGameOverSaveBusy) { GameOverSaveSlot = SaveSubsystem->FindLatestExistingSaveSlot(); }
	if (URPGGameOverMenu* Menu = GameOverMenu.Get())
	{
		const bool bChoosing = GameOverPhase == EGameOverPhase::Choosing;
		FText Feedback = GameOverError;
		if (!bChoosing)
		{
			Feedback = GameOverPhase == EGameOverPhase::LoadingSave
				? LOCTEXT("Restoring", "Loading save…") : LOCTEXT("Returning", "Returning to title…");
		}
		else if (Feedback.IsEmpty() && bGameOverSaveBusy) { Feedback = LOCTEXT("SaveBusy", "Waiting for the save system…"); }
		else if (Feedback.IsEmpty() && GameOverSaveSlot.IsEmpty()) { Feedback = LOCTEXT("NoSave", "No save is available."); }

		Menu->SetActions(bChoosing && !bGameOverSaveBusy && !GameOverSaveSlot.IsEmpty(), bChoosing, Feedback);
	}
}

void ARPGGameMode::ContinueFromGameOver()
{
	if (GameOverPhase != EGameOverPhase::Choosing || SaveSubsystem->IsSaveOrLoadInProgress() || GameZoneSubsystem->IsTravelling()) { return; }
	RefreshGameOverMenu(true);
	if (GameOverSaveSlot.IsEmpty()) { return; }

	GameOverPhase = EGameOverPhase::LoadingSave;
	GameOverError = {};
	RefreshGameOverMenu();
	if (UUIControlComponent* UI = GameOverControl.Get()) { UI->SetExclusiveMenuInputEnabled(GameOverRequestId, false); }
	GetGameOverTravelSubsystem()->BeginRetry(*SaveSubsystem, GameOverRequestId, GameOverReason);
	StartGameSession(GameOverSaveSlot);
}

void ARPGGameMode::ReturnToTitleFromGameOver()
{
	if (GameOverPhase != EGameOverPhase::Choosing) { return; }
	const FString TitleMap = GetTitleMapPackage();
	if (TitleMap.IsEmpty() || !FPackageName::DoesPackageExist(TitleMap))
	{
		RecoverGameOverMenu(LOCTEXT("TitleMapUnavailable", "The title screen could not be opened."));
		return;
	}

	GameOverPhase = EGameOverPhase::ReturningToTitle;
	GameOverError = {};
	RefreshGameOverMenu();
	if (UUIControlComponent* UI = GameOverControl.Get()) { UI->SetExclusiveMenuInputEnabled(GameOverRequestId, false); }
	UGameplayStatics::OpenLevel(this, FName(TitleMap));
}

void ARPGGameMode::RecoverGameOverMenu(const FText& Error)
{
	GetGameOverTravelSubsystem()->ClearRetry(GameOverRequestId);
	GameOverPhase = EGameOverPhase::Choosing;
	GameOverError = Error;
	RefreshGameOverMenu(true);
	if (UUIControlComponent* UI = GameOverControl.Get()) { UI->SetExclusiveMenuInputEnabled(GameOverRequestId, true); }
}

void ARPGGameMode::HandleGameOverTravelFailure(UWorld* World, ETravelFailure::Type Failure, const FString& Diagnostic)
{
	if (GameOverPhase == EGameOverPhase::ReturningToTitle && World == GetWorld())
	{
		RecoverGameOverMenu(LOCTEXT("TitleTravelFailed", "The title screen could not be opened."));
	}
}

UGameOverTravelSubsystem* ARPGGameMode::GetGameOverTravelSubsystem() const
{
	return GetGameInstance()->GetSubsystem<UGameOverTravelSubsystem>();
}

void ARPGGameMode::AdoptGameOverRetry()
{
	const FGameOverRetry& Retry = GetGameOverTravelSubsystem()->GetRetry();
	if (Retry.RequestId.IsValid() && !IsGameOverActive())
	{
		GameOverRequestId = Retry.RequestId;
		GameOverReason = Retry.Reason;
		GameOverPhase = EGameOverPhase::LoadingSave;
		StartGameOverTicker();
	}
}

void ARPGGameMode::CompleteGameOverRetry(const FGameZoneArrival& Arrival, APlayerController* Player)
{
	if (GameOverPhase != EGameOverPhase::LoadingSave || Arrival.Reason != EGameZoneArrivalReason::LoadSave) { return; }

	const FGameOverRetry& Retry = GetGameOverTravelSubsystem()->GetRetry();
	if (Retry.RequestId == GameOverRequestId && !Retry.Failure.IsSet() && Retry.LoadOperationId == SaveSubsystem->GetLoadOperationId() &&
		SaveSubsystem->HasCompletedLoadRequest(Arrival.SaveLoadRequestId))
	{
		ResetGameOver(Player);
	}
}

void ARPGGameMode::ResetGameOver(APlayerController* Player)
{
	const FGuid FinishedRequestId = GameOverRequestId;
	GameOverRequestId.Invalidate();
	GameOverPhase = EGameOverPhase::Inactive;
	GameOverReason = {};
	GameOverSaveSlot.Reset();
	GameOverError = {};
	GetGameOverTravelSubsystem()->ClearRetry(FinishedRequestId);
	StopWaitingForDeath();
	FTSTicker::RemoveTicker(GameOverTicker);
	GameOverTicker.Reset();
	UUIControlComponent* UI = GameOverControl.Get();
	if (!UI && Player) { UI = Player->FindComponentByClass<UUIControlComponent>(); }
	GameOverControl.Reset();
	GameOverMenu.Reset();
	if (UI) { UI->EndExclusiveMenu(FinishedRequestId, ERPGControlMode::Gameplay); }
	RefreshPlayerActionAvailability();
}

#undef LOCTEXT_NAMESPACE
