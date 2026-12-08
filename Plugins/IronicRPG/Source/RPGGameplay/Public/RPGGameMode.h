// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "GameFramework/GameModeBase.h"

#include "Assets/RPGAssetManager.h"
#include "Kismet/GameplayStatics.h"

#include "SaveGameSubsystem.h"
#include "SaveGame/RPGSaveGame.h"

#include "CharacterSubsystem.h"
#include "Characters/BaseCharacter.h"
#include "Controllers/PlayerActionPolicy.h"

#include "GameZoneSubsystem.h"

#include "LoadingScreenSubsystem.h"

#include "RPGGameMode.generated.h"

DECLARE_LOG_CATEGORY_EXTERN(LogRPGGameMode, Log, All);
DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnPlayerActionAvailabilityChanged);

class UCombatComponent;
class UGameOverTravelSubsystem;
class URPGGameOverMenu;
class UUIControlComponent;

USTRUCT(BlueprintType)
struct FPlayerActionRule
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category="Player Action")
	bool bBlockInCombat = true;

	UPROPERTY(EditAnywhere, Category="Player Action")
	bool bBlockInDialogue = false;
};

/**
 * The base game mode for the Ironic RPG plugin.
 */
UCLASS()
class RPGGAMEPLAY_API ARPGGameMode : public AGameModeBase, public IPlayerActionPolicy
{
	GENERATED_BODY()

public:
	ARPGGameMode(const FObjectInitializer& ObjectInitializer);

protected:
	virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
	virtual void StartPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual bool SetPause(APlayerController* Player, FCanUnpause CanUnpauseDelegate = FCanUnpause()) override;

	virtual void GetSeamlessTravelActorList(bool bToTransition, TArray<AActor*>& ActorList) override;
	virtual void PostSeamlessTravel() override;

	virtual AActor* ChoosePlayerStart_Implementation(AController* Player) override;

public:
	UFUNCTION(BlueprintPure, Category = "RPG|Game", meta=(WorldContext = "WorldContextObject"))
	static ARPGGameMode* GetRPGGameMode(UObject* WorldContextObject);

	// Start the game from the menu
	UFUNCTION(BlueprintCallable, Category = "RPG|Game")
	virtual void StartGameSession(const FString& SlotName = TEXT(""));

	UFUNCTION(BlueprintCallable, Category = "RPG|Game")
	virtual void RequestTeleportTo(const FGameZoneContext& NewContext);

	UFUNCTION(BlueprintCallable, Category = "RPG|Game")
	virtual void AwakenSpawnablePoints();

	virtual FPlayerActionAvailability QueryPlayerAction(FGameplayTag Action, const APlayerController& Player) const override;
	virtual bool AllowsGameSaveWrites() const override { return !IsGameOverActive(); }

	UFUNCTION(BlueprintCallable, Category="RPG|Player Actions", meta=(GameplayTagFilter="Player.Action"))
	FGuid AddPlayerActionRestriction(FGameplayTag Action, const FText& Reason);

	UFUNCTION(BlueprintCallable, Category="RPG|Player Actions")
	bool RemovePlayerActionRestriction(FGuid Handle);

	/** Requests a player operation on an in-game slot. Slot zero is available for loading the autosave. */
	UFUNCTION(BlueprintCallable, Category="RPG|Player Actions", meta=(GameplayTagFilter="Player.Action"))
	FPlayerActionAvailability RequestPlayerSlotAction(APlayerController* Player, FGameplayTag Action, int32 SlotIndex);

public:
	UFUNCTION(BlueprintCallable, Category="RPG|Game Over", meta=(GameplayTagFilter="GameOver.Reason"))
	FGuid RequestGameOver(FGameplayTag Reason, bool bWaitForPresentation = false);

	UFUNCTION(BlueprintCallable, Category="RPG|Game Over")
	bool CompleteGameOverPresentation(FGuid RequestId);

	UFUNCTION(BlueprintPure, Category="RPG|Game Over")
	bool IsGameOverActive() const { return GameOverPhase != EGameOverPhase::Inactive; }

	UFUNCTION(BlueprintPure, Category="RPG|Game Over")
	FGameplayTag GetGameOverReason() const { return GameOverReason; }

public:
	UPROPERTY(BlueprintAssignable, Category="RPG|Player Actions")
	FOnPlayerActionAvailabilityChanged OnPlayerActionAvailabilityChanged;

protected:
	UFUNCTION(BlueprintNativeEvent, Category = "RPG|LoadingScreen")
	void PostStartGameSession();
	virtual void PostStartGameSession_Implementation() {}

protected:
	UPROPERTY(BlueprintReadOnly, Category = "RPG|Game")
	USaveGameSubsystem* SaveSubsystem;

	UPROPERTY(BlueprintReadOnly, Category = "RPG|Game")
	UGameZoneSubsystem* GameZoneSubsystem;

	UPROPERTY(BlueprintReadOnly, Category = "RPG|Character")
	UCharacterSubsystem* CharacterSubsystem;

private:
	friend class URPGGameOverMenu;

	enum class EGameOverPhase : uint8
	{
		Inactive,
		WaitingForPresentation,
		Choosing,
		LoadingSave,
		ReturningToTitle
	};

	void StartGameOverTracking();
	void StopGameOverTracking();
	void UnbindGameOverParty();

	UFUNCTION()
	void RefreshGameOverParty();

	void EvaluatePartyWipe(UCombatComponent* ChangedCombat);
	UCombatComponent* FindReadyPartyCombat(FRPGId MemberId) const;
	bool HasLivingPartyMember() const;
	FGuid StartGameOver(FGameplayTag Reason, bool bWaitForPresentation, UCombatComponent* FinalDeath);
	void HandleDeathPresentation(FGuid DeathRequestId, bool bPresented);
	void ScheduleGameOverMenu(bool bPresented);
	void StopWaitingForDeath();
	void StartGameOverTicker();
	bool UpdateGameOver(float DeltaTime);
	bool AcquireGameOverControl();
	void ShowGameOverMenu();
	void RefreshGameOverMenu(bool bRefreshSlot = false);
	void ContinueFromGameOver();
	void ReturnToTitleFromGameOver();
	void RecoverGameOverMenu(const FText& Error);
	void HandleGameOverTravelFailure(UWorld* World, ETravelFailure::Type Failure, const FString& Diagnostic);
	UGameOverTravelSubsystem* GetGameOverTravelSubsystem() const;
	void AdoptGameOverRetry();
	void CompleteGameOverRetry(const FGameZoneArrival& Arrival, APlayerController* Player);
	void ResetGameOver(APlayerController* Player = nullptr);

private:
	UPROPERTY(EditDefaultsOnly, Category="RPG|Game Over")
	TSubclassOf<URPGGameOverMenu> GameOverWidgetClass;

	UPROPERTY(EditDefaultsOnly, Category="RPG|Game Over", meta=(ClampMin="1"))
	float GameOverPresentationTimeout = 15.f;

	EGameOverPhase GameOverPhase = EGameOverPhase::Inactive;
	FGuid GameOverRequestId;
	FGameplayTag GameOverReason;
	TMap<TWeakObjectPtr<UCombatComponent>, FDelegateHandle> PartyCombatHandles;
	TWeakObjectPtr<UCombatComponent> FinalDeathSource;
	FGuid FinalDeathRequestId;
	FDelegateHandle FinalDeathHandle;
	FTSTicker::FDelegateHandle GameOverTicker;
	TWeakObjectPtr<UUIControlComponent> GameOverControl;
	TWeakObjectPtr<URPGGameOverMenu> GameOverMenu;
	TWeakObjectPtr<class APlayerCameraManager> GameOverFadeCamera;
	FString GameOverSaveSlot;
	FText GameOverError;
	double GameOverDeadline = 0.0;
	double GameOverMenuTime = 0.0;
	bool bGameOverSaveBusy = false;

private:
	/** Registers the player actions handled by this game mode and their state-based restrictions. */
	UPROPERTY(EditDefaultsOnly, Category="RPG|Player Actions", meta=(Categories="Player.Action"))
	TMap<FGameplayTag, FPlayerActionRule> PlayerActionRules;

private:
	UFUNCTION()
	void RefreshPlayerActionAvailability();

	UFUNCTION()
	void HandlePlayerPawnChanged(APawn* OldPawn, APawn* NewPawn);

	UFUNCTION()
	void HandleZoneArrival(const FGameZoneArrival& Arrival, APlayerController* PlayerController);

	void ObserveCombatWorld();
	void HandleSaveLoaded();
	void HandleSaveLoadFailed(const FString& Diagnostic);

	virtual void PostLogin(APlayerController* NewPlayer) override;
	virtual void Logout(AController* Exiting) override;

private:
	struct FPlayerActionRestriction
	{
		FGuid Handle;
		FGameplayTag Action;
		FText Reason;
	};
	TArray<FPlayerActionRestriction> PlayerActionRestrictions;
	TWeakObjectPtr<class UCombatSignalSubsystem> ObservedCombat;
	bool bApplyingPlayerSlotAction = false;
};
