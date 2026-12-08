// Copyright Ironic Studio. All Rights Reserved.


#include "RPGGameMode.h"
#include "Characters/CombatSignalSubsystem.h"
#include "Characters/Components/CombatComponent.h"
#include "Components/UIControlComponent.h"
#include "GameFramework/PlayerController.h"
#include "UI/RPGGameOverMenu.h"

DEFINE_LOG_CATEGORY(LogRPGGameMode);

#define LOCTEXT_NAMESPACE "RPGPlayerActions"

ARPGGameMode::ARPGGameMode(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bUseSeamlessTravel = true;
	GameOverWidgetClass = URPGGameOverMenu::StaticClass();

	const FPlayerActionRule CombatRestricted;
	const FPlayerActionRule CombatAndDialogueRestricted{true, true};
	PlayerActionRules = {
		{RPGPlayerActions::EditParty, CombatAndDialogueRestricted},
		{RPGPlayerActions::EditQuickCombatItems, CombatRestricted},
		{RPGPlayerActions::EditEquipment, CombatRestricted},
		{RPGPlayerActions::EditSkills, CombatRestricted},
		{RPGPlayerActions::UseInventoryItem, CombatRestricted},
		{RPGPlayerActions::SaveGame, CombatAndDialogueRestricted},
		{RPGPlayerActions::LoadGame, CombatAndDialogueRestricted}
	};
}

void ARPGGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
	Super::InitGame(MapName, Options, ErrorMessage);

	SaveSubsystem = GetGameInstance()->GetSubsystem<USaveGameSubsystem>();
	check(SaveSubsystem);

	GameZoneSubsystem = GetGameInstance()->GetSubsystem<UGameZoneSubsystem>();
	check(GameZoneSubsystem);

	CharacterSubsystem = GetGameInstance()->GetSubsystem<UCharacterSubsystem>();
	check(CharacterSubsystem);
	AdoptGameOverRetry();

#if WITH_EDITOR
	GameZoneSubsystem->OnStartGameInstantly.AddWeakLambda(this, [this]()
		{
			StartGameSession();
		});
#endif // WITH_EDITOR

}

void ARPGGameMode::StartPlay()
{
	ObserveCombatWorld();
	CharacterSubsystem->OnPartyReady.AddUniqueDynamic(this, &ARPGGameMode::RefreshPlayerActionAvailability);
	GameZoneSubsystem->OnArrivalReady.AddUniqueDynamic(this, &ARPGGameMode::HandleZoneArrival);
	SaveSubsystem->OnSaveGameLoadCompleted.AddUObject(this, &ARPGGameMode::HandleSaveLoaded);
	SaveSubsystem->OnSaveGameLoadFailed.AddUObject(this, &ARPGGameMode::HandleSaveLoadFailed);
	StartGameOverTracking();
	Super::StartPlay();
}

void ARPGGameMode::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	StopGameOverTracking();
	if (UCombatSignalSubsystem* Signals = ObservedCombat.Get()) { Signals->OnCombatContextChanged.RemoveAll(this); }
	if (CharacterSubsystem) { CharacterSubsystem->OnPartyReady.RemoveAll(this); }
	if (GameZoneSubsystem) { GameZoneSubsystem->OnArrivalReady.RemoveAll(this); }
	if (SaveSubsystem)
	{
		SaveSubsystem->OnSaveGameLoadCompleted.RemoveAll(this);
		SaveSubsystem->OnSaveGameLoadFailed.RemoveAll(this);
	}

	Super::EndPlay(EndPlayReason);
}

bool ARPGGameMode::SetPause(APlayerController* Player, FCanUnpause CanUnpauseDelegate)
{
	if (GameOverPhase == EGameOverPhase::WaitingForPresentation || GameOverPhase == EGameOverPhase::Choosing) { return false; }
	return Super::SetPause(Player, MoveTemp(CanUnpauseDelegate));
}

void ARPGGameMode::GetSeamlessTravelActorList(bool bToTransition, TArray<AActor*>& ActorList)
{
	Super::GetSeamlessTravelActorList(bToTransition, ActorList);

}

void ARPGGameMode::PostSeamlessTravel()
{
	Super::PostSeamlessTravel();
	PlayerActionRestrictions.Reset();
	ObserveCombatWorld();
	AdoptGameOverRetry();
	GameZoneSubsystem->HandlePostSeamlessTravel();
}

void ARPGGameMode::PostLogin(APlayerController* NewPlayer)
{
	Super::PostLogin(NewPlayer);
	if (NewPlayer) { NewPlayer->OnPossessedPawnChanged.AddUniqueDynamic(this, &ARPGGameMode::HandlePlayerPawnChanged); }
}

void ARPGGameMode::Logout(AController* Exiting)
{
	if (auto* Player = Cast<APlayerController>(Exiting)) { Player->OnPossessedPawnChanged.RemoveAll(this); }
	Super::Logout(Exiting);
}

void ARPGGameMode::ObserveCombatWorld()
{
	UCombatSignalSubsystem* Signals = GetWorld()->GetSubsystem<UCombatSignalSubsystem>();
	if (Signals == ObservedCombat.Get()) { return; }
	if (UCombatSignalSubsystem* Previous = ObservedCombat.Get()) { Previous->OnCombatContextChanged.RemoveAll(this); }
	ObservedCombat = Signals;
	if (Signals) { Signals->OnCombatContextChanged.AddUObject(this, &ARPGGameMode::RefreshPlayerActionAvailability); }
}

void ARPGGameMode::HandlePlayerPawnChanged(APawn* OldPawn, APawn* NewPawn)
{
	RefreshPlayerActionAvailability();
}

void ARPGGameMode::HandleZoneArrival(const FGameZoneArrival& Arrival, APlayerController* PlayerController)
{
	CompleteGameOverRetry(Arrival, PlayerController);
	RefreshGameOverParty();
	RefreshPlayerActionAvailability();
}

void ARPGGameMode::HandleSaveLoaded()
{
	PlayerActionRestrictions.Reset();
	RefreshPlayerActionAvailability();
}

void ARPGGameMode::HandleSaveLoadFailed(const FString& Diagnostic)
{
	RefreshPlayerActionAvailability();
}

void ARPGGameMode::RefreshPlayerActionAvailability()
{
	OnPlayerActionAvailabilityChanged.Broadcast();
}

FPlayerActionAvailability ARPGGameMode::QueryPlayerAction(FGameplayTag Action, const APlayerController& Player) const
{
	const FPlayerActionRule* Rule = PlayerActionRules.Find(Action);
	if (!Rule || !RPGPlayerActions::IsActionTag(Action))
	{
		return FPlayerActionAvailability::Blocked(LOCTEXT("UnknownAction", "This player action has no availability rule."));
	}
	if (IsGameOverActive())
	{
		return FPlayerActionAvailability::Blocked(LOCTEXT("GameOver", "This action is unavailable during Game Over."));
	}
	if (Player.GetWorld() != GetWorld() || !SaveSubsystem || !GameZoneSubsystem || !CharacterSubsystem || bApplyingPlayerSlotAction ||
		GameZoneSubsystem->IsTravelling() || SaveSubsystem->IsSaveOrLoadInProgress())
	{
		return FPlayerActionAvailability::Blocked(LOCTEXT("SessionBusy", "Wait until the current game operation is complete."));
	}

	APawn* Pawn = Player.GetPawn();
	if (!IsValid(Pawn) || Pawn->IsActorBeingDestroyed() || (Action != RPGPlayerActions::EditParty && CharacterSubsystem->IsPartyUpdateInProgress()))
	{
		return FPlayerActionAvailability::Blocked(LOCTEXT("PartyNotReady", "Wait until the party is ready."));
	}
	if (const auto* Combat = Pawn->FindComponentByClass<UCombatComponent>(); Combat && (Combat->IsDeathRequested() || Combat->IsCharacterDead()))
	{
		return FPlayerActionAvailability::Blocked(LOCTEXT("PlayerIncapacitated", "This action is unavailable while the controlled character is down."));
	}

	if (const auto* Signals = GetWorld()->GetSubsystem<UCombatSignalSubsystem>(); Rule->bBlockInCombat && Signals)
	{
		const FCombatParticipationInfo Participation = Signals->QueryCombatParticipation(Pawn);
		if (Participation.bPartyInCombat || Participation.bInCombatGroup)
		{
			return FPlayerActionAvailability::Blocked(LOCTEXT("InCombat", "This action is unavailable while the party is in combat."));
		}
	}

	if (Rule->bBlockInDialogue)
	{
		const auto* Dialogue = Cast<IPlayerDialogueState>(Player.FindComponentByInterface(UPlayerDialogueState::StaticClass()));
		if (Dialogue && Dialogue->IsPlayerDialogueActive())
		{
			return FPlayerActionAvailability::Blocked(LOCTEXT("InDialogue", "This action is unavailable during dialogue."));
		}
	}

	for (const FPlayerActionRestriction& Restriction : PlayerActionRestrictions)
	{
		if (Restriction.Action == Action) { return FPlayerActionAvailability::Blocked(Restriction.Reason); }
	}
	return {};
}

FGuid ARPGGameMode::AddPlayerActionRestriction(FGameplayTag Action, const FText& Reason)
{
	if (!RPGPlayerActions::IsActionTag(Action) || !PlayerActionRules.Contains(Action)) { return {}; }

	const FGuid Handle = FGuid::NewGuid();
	PlayerActionRestrictions.Add({Handle, Action, Reason.IsEmptyOrWhitespace() ? LOCTEXT("Restricted", "This action is currently unavailable.") : Reason});
	RefreshPlayerActionAvailability();
	return Handle;
}

bool ARPGGameMode::RemovePlayerActionRestriction(FGuid Handle)
{
	const int32 Index = PlayerActionRestrictions.IndexOfByPredicate([Handle](const FPlayerActionRestriction& Restriction)
	{
		return Restriction.Handle == Handle;
	});
	if (Index == INDEX_NONE) { return false; }
	PlayerActionRestrictions.RemoveAt(Index);
	RefreshPlayerActionAvailability();
	return true;
}

FPlayerActionAvailability ARPGGameMode::RequestPlayerSlotAction(APlayerController* Player, FGameplayTag Action, int32 SlotIndex)
{
	const bool bSave = Action == RPGPlayerActions::SaveGame;
	if ((!bSave && Action != RPGPlayerActions::LoadGame) || SlotIndex < 0 || (bSave && SlotIndex == 0))
	{
		return FPlayerActionAvailability::Blocked(LOCTEXT("InvalidSlotAction", "Choose a valid save slot."));
	}
	const FPlayerActionAvailability Availability = UPlayerActionLibrary::GetPlayerActionAvailability(Player, Action);
	if (!Availability.bAllowed) { return Availability; }
	if (!SaveSubsystem || Player->GetWorld() != GetWorld())
	{
		return FPlayerActionAvailability::Blocked(LOCTEXT("SaveUnavailable", "The save system is not ready."));
	}
	const FString Slot = SaveSubsystem->GetValidSlotName(SlotIndex);
	if (!SaveSubsystem->IsSlotNameValid(Slot) || (!bSave && !SaveSubsystem->DoesSaveExist(Slot)))
	{
		return FPlayerActionAvailability::Blocked(LOCTEXT("InvalidSlot", "This save slot is unavailable."));
	}

	TGuardValue<bool> ApplyingAction(bApplyingPlayerSlotAction, true);
	if (bSave)
	{
		return SaveSubsystem->SaveGameToSlot(Slot, false) ? FPlayerActionAvailability{} :
			FPlayerActionAvailability::Blocked(LOCTEXT("WriteFailed", "Could not write the save slot."));
	}
	if (auto* UI = Player->FindComponentByClass<UUIControlComponent>()) { UI->CloseAllWidgetsInLayer(ERPGUILayer::Menu); }
	StartGameSession(Slot);
	return {};
}

AActor* ARPGGameMode::ChoosePlayerStart_Implementation(AController* Player)
{
	return Super::ChoosePlayerStart_Implementation(Player);
}

ARPGGameMode* ARPGGameMode::GetRPGGameMode(UObject* WorldContextObject)
{
	if (!WorldContextObject)
	{
		return nullptr;
	}

	return Cast<ARPGGameMode>(UGameplayStatics::GetGameMode(WorldContextObject));
}

void ARPGGameMode::StartGameSession(const FString& SlotName)
{
	SaveSubsystem->LoadGame(SlotName);

	PostStartGameSession();
}

void ARPGGameMode::RequestTeleportTo(const FGameZoneContext& NewContext)
{
	if (!GameZoneSubsystem)
    {
        return;
    }

    GameZoneSubsystem->EnterGameZone(NewContext);
}

void ARPGGameMode::AwakenSpawnablePoints()
{
	/*for (TActorIterator<ASpawnablePoint> It(GetWorld()); It; ++It)
	{
		ASpawnablePoint* SpawnPoint = *It;
		if (SpawnPoint && SpawnPoint->CanSpawnOnLevelLoaded())
		{
			SpawnPoint->Awaken();
		}
	}*/
}

#undef LOCTEXT_NAMESPACE
