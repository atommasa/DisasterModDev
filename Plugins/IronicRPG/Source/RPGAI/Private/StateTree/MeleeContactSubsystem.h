// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "StateTree/MeleeContactSettings.h"
#include "Subsystems/WorldSubsystem.h"
#include "MeleeContactSubsystem.generated.h"

class ACharacter;
class AController;
class UCombatSignalSubsystem;
class UGameplayTask;
struct FMeleeContactWindow;

/** A snapshot applied to every candidate after navigation projection, including avoidance fallbacks. */
struct FMeleeContactConstraint
{
	bool bActive = false;
	bool bHolding = false;
	bool bRecovering = false;
	FVector Origin = FVector::ZeroVector;
	float Radius = 0.0f;

	FVector LimitGoal(const FVector& Start, const FVector& Goal) const;
	bool AllowsGoal(const FVector& Start, const FVector& Goal) const;
};

/** Only admitted melee tasks publish leases; ordinary AI positioning consumes the movement constraint. */
UCLASS()
class UMeleeContactSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()
public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	FGuid Begin(ACharacter* Attacker, AActor* Defender, float AttackRange);
	bool Refresh(FGuid Handle, bool bExecuting);
	void End(FGuid Handle);
	FMeleeContactConstraint Query(ACharacter* Defender, const FMeleeContactSettings& Settings);
	virtual void Deinitialize() override;

private:
	struct FAttack
	{
		FGuid Handle;
		TWeakObjectPtr<ACharacter> Attacker;
		TWeakObjectPtr<AActor> Defender;
		TWeakObjectPtr<AController> Controller;
		float Range = 0.0f;
		double ExpiresAt = 0.0;
		bool bExecuting = false;
		bool bPlayerWindow = false;
		TWeakObjectPtr<UGameplayTask> Owner;
		float MaxHoldDuration = 0.0f;
	};
	struct FContact
	{
		TWeakObjectPtr<ACharacter> Defender;
		FVector Origin = FVector::ZeroVector;
		double LastPressureTime = 0.0;
		bool bHolding = false;
		double LastLegacyPressureTime = -DBL_MAX;
		double PlayerHoldUntil = 0.0;
		bool bPlayerHoldStarted = false;
	};

private:
	void Prune();
	void OnPlayerContactWindow(const FMeleeContactWindow& Window);

private:
	FDelegateHandle PlayerWindowHandle;
	TWeakObjectPtr<UCombatSignalSubsystem> Signals;
	TArray<FAttack> Attacks;
	TArray<FContact> Contacts;
};
