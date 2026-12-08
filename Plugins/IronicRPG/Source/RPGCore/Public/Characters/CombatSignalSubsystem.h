// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "CombatSignalSubsystem.generated.h"

class UGameplayTask;
class ACharacter;

/** Bounded action lifecycle fact; upper modules decide how ordinary positioning responds. */
struct RPGCORE_API FMeleeContactWindow
{
	FGuid Handle;
	TWeakObjectPtr<UGameplayTask> Owner;
	TWeakObjectPtr<ACharacter> Attacker;
	TWeakObjectPtr<AActor> Defender;
	float Range = 0.0f;
	float MaxHoldDuration = 0.0f;
	double EndsAt = 0.0;
	bool bEnded = false;
};
DECLARE_MULTICAST_DELEGATE_OneParam(FOnMeleeContactWindow, const FMeleeContactWindow&);

UENUM(BlueprintType)
enum class ECombatSignalKind : uint8 { Damage, AttackStarted, EngagementStarted };

DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnCombatSignal, ECombatSignalKind, AActor*, AActor*);
DECLARE_MULTICAST_DELEGATE_TwoParams(FOnAICombatTargetChanged, AActor*, AActor*);
DECLARE_DELEGATE_RetVal_OneParam(AActor*, FCombatTargetProvider, AActor*);
DECLARE_DELEGATE_RetVal_OneParam(TArray<AActor*>, FCombatOpponentsProvider, AActor*);
DECLARE_DELEGATE_RetVal_OneParam(bool, FCombatTargetPinnedProvider, AActor*);

struct FCombatParticipationInfo
{
	bool bReady = false;
	bool bInCombatGroup = false;
	bool bPartyInCombat = false;
};

DECLARE_DELEGATE_RetVal_OneParam(FCombatParticipationInfo, FCombatParticipationProvider, AActor*);
DECLARE_MULTICAST_DELEGATE_ThreeParams(FOnCombatDeathRequested, AActor*, FGuid, const FCombatParticipationInfo&);
DECLARE_MULTICAST_DELEGATE_OneParam(FOnCombatReviveCompleted, AActor*);

/** World-local combat facts. Observers decide whether to participate in combat. */
UCLASS(NotBlueprintType, NotBlueprintable)
class RPGCORE_API UCombatSignalSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()
public:
	bool Report(ECombatSignalKind Kind, AActor* Source, AActor* Target);
	/** Native adapter facts; the upper combat module owns target storage and handoff policy. */
	void ReportAICombatTarget(AActor* Character, AActor* Target);
	AActor* QueryCombatTarget(AActor* Character) const;
	bool IsCombatTargetPinned(AActor* Character) const;
	TArray<AActor*> QueryCombatOpponents(AActor* Character) const;
	FCombatParticipationInfo QueryCombatParticipation(AActor* Character) const;
	void NotifyCombatContextChanged();
public:
	FSimpleMulticastDelegate OnCombatContextChanged;
	FCombatParticipationProvider CombatParticipationProvider;
	FOnCombatSignal OnSignal;
	FOnCombatDeathRequested OnDeathRequested;
	FOnCombatReviveCompleted OnReviveCompleted;
	FOnMeleeContactWindow OnMeleeContactWindow;
	FOnAICombatTargetChanged OnAICombatTargetChanged;
	FCombatTargetProvider CombatTargetProvider;
	FCombatTargetPinnedProvider CombatTargetPinnedProvider;
	FCombatOpponentsProvider CombatOpponentsProvider;
};
