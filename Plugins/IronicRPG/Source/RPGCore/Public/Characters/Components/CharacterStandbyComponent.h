// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Engine/EngineTypes.h"
#include "GameplayTagContainer.h"
#include "CharacterStandbyComponent.generated.h"

class ABaseCharacter;
class ACharacter;
class APawn;
class AController;
class UAbilitySystemComponent;
class UCombatComponent;
class UCombatSignalSubsystem;
class URPGCharacterMovementComponent;
struct FCharacterAnimMontageRequest;

UENUM(BlueprintType)
enum class ECharacterStandbyState : uint8 { Disabled, Blocked, Waiting, Loading, Playing };

/** Event-driven standby eligibility, scheduling and ownership of one idle montage request. */
UCLASS(ClassGroup=(Character), meta=(BlueprintSpawnableComponent))
class RPGCORE_API UCharacterStandbyComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UCharacterStandbyComponent(const FObjectInitializer& ObjectInitializer);
	virtual void Activate(bool bReset = false) override;
	virtual void Deactivate() override;

	UFUNCTION(BlueprintCallable, Category = "RPG|Standby")
	void StartStandby();

	UFUNCTION(BlueprintCallable, Category = "RPG|Standby")
	void EndStandby();

	// A meaningful one-shot activity restarts the full wait, without creating a persistent state.
	UFUNCTION(BlueprintCallable, Category = "RPG|Standby")
	void NotifyActivity();

	UFUNCTION(BlueprintCallable, Category = "RPG|Standby")
	void ReevaluateStandby();

	UFUNCTION(BlueprintCallable, Category = "RPG|Standby")
	void SetStandbyTagQueries(const FGameplayTagQuery& Required, const FGameplayTagQuery& Blocked);

	UFUNCTION(BlueprintPure, Category = "RPG|Standby")
	FGameplayTagContainer GetStandbyContextTags() const { return ContextTags; }

	UFUNCTION(BlueprintPure, Category = "RPG|Standby")
	ECharacterStandbyState GetStandbyState() const { return State; }

	UFUNCTION(BlueprintPure, Category = "RPG|Standby")
	bool IsStandbyEligible() const { return bEligible; }

	UFUNCTION(BlueprintPure, Category = "RPG|Standby")
	float GetRemainingStandbyTime() const;

	// Each source owns a unique handle. Releasing one handle cannot release another source.
	UFUNCTION(BlueprintCallable, Category = "RPG|Standby")
	FGuid AcquireStandbySuppression(UObject* Source, FGameplayTag Reason);

	UFUNCTION(BlueprintCallable, Category = "RPG|Standby")
	bool ReleaseStandbySuppression(const UObject* Source, FGuid Handle);

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(EEndPlayReason::Type Reason) override;

protected:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Standby")
	bool bStartStandbyWhenBeginPlay = true;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Standby", meta=(ClampMin="0.01", Units="s"))
	float MinStandbyInterval = 20.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Standby", meta=(ClampMin="0.01", Units="s"))
	float MaxStandbyInterval = 40.f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Standby", meta=(ClampMin="0.0", Units="s"))
	float StandbyBlendOutTime = 0.2f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Standby")
	FGameplayTag StandbyAnimTag;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Standby|Eligibility")
	FGameplayTagQuery RequiredTags;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Standby|Eligibility")
	FGameplayTagQuery BlockedTags;

private:
	void RefreshSources();
	void UnbindSources();
	FGameplayTagContainer BuildContext() const;
	bool MatchesEligibility() const;
	void ScheduleStandby();
	void TriggerStandbyAction();
	void CancelOwnPlayback();
	void HandleRequestSettled(uint32 RequestGeneration);
	void HandlePlaybackEnded(uint32 RequestGeneration);
	void HandleTagsChanged(FGameplayTag Tag, int32 Count);
	void HandleCombatChanged(bool bInCombat);
	void HandleCharacterInitializing(ABaseCharacter* Character);
	void HandleCharacterInitialized(ABaseCharacter* Character);
	void HandleCharacterEnding(ABaseCharacter* Character);
	void PruneSuppressions();

	UFUNCTION()
	void HandleMovementInputChanged();

	UFUNCTION()
	void HandleMovementModeChanged(ACharacter* Character, EMovementMode PreviousMode, uint8 PreviousCustomMode);

	UFUNCTION()
	void HandleControllerChanged(APawn* Pawn, AController* OldController, AController* NewController);

	UFUNCTION()
	void HandleSuppressorEndPlay(AActor* Actor, EEndPlayReason::Type Reason);

	UFUNCTION()
	void HandleSuppressorDestroyed(AActor* Actor);

private:
	struct FSuppression
	{
		TWeakObjectPtr<UObject> Source;
		FGameplayTag Reason;
	};

	TWeakObjectPtr<ABaseCharacter> OwnerCharacter;
	TWeakObjectPtr<URPGCharacterMovementComponent> BoundMovement;
	TWeakObjectPtr<UCombatComponent> BoundCombat;
	TWeakObjectPtr<UAbilitySystemComponent> BoundASC;
	TWeakObjectPtr<UCombatSignalSubsystem> BoundSignals;
	TMap<FGuid, FSuppression> Suppressions;
	TSharedPtr<const FCharacterAnimMontageRequest> ActiveRequest;
	FDelegateHandle RequestSettledHandle;
	FDelegateHandle PlaybackEndedHandle;
	FDelegateHandle TagsHandle;
	FDelegateHandle CombatHandle;
	FDelegateHandle ContextHandle;
	FDelegateHandle InitializingHandle;
	FDelegateHandle InitializedHandle;
	FDelegateHandle CharacterEndingHandle;
	FDelegateHandle GarbageCollectedHandle;
	FTimerHandle StandbyTimer;
	FGameplayTagContainer ContextTags;
	ECharacterStandbyState State = ECharacterStandbyState::Disabled;
	uint32 Generation = 0;
	bool bEnabled = false;
	bool bEligible = false;
	bool bEnding = false;
	bool bCharacterChanging = false;
	bool bReevaluating = false;
	bool bReevaluateAgain = false;
};
