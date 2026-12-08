// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "CombatPartySwitchTypes.generated.h"

class ABaseCharacter;

UENUM(BlueprintType)
enum class ECombatPartySwitchMode : uint8
{
	Normal,
	Special
};

UENUM(BlueprintType)
enum class ECombatPartySwitchReason : uint8
{
	Manual,
	ControlledCharacterDown
};

UENUM(BlueprintType)
enum class ECombatPartySwitchPhase : uint8
{
	FadeOut,
	Move,
	AwaitingPresentation,
	Committed
};

UENUM(BlueprintType)
enum class ECombatPartySwitchRequestResult : uint8
{
	Accepted,
	Busy,
	NotInCombat,
	InvalidCharacter,
	Unavailable,
	NoValidPlacement,
	CameraUnavailable,
	OnCooldown
};

UENUM(BlueprintType)
enum class ECombatPartySwitchResult : uint8
{
	Completed,
	Interrupted,
	Blocked,
	TimedOut
};

USTRUCT(BlueprintType)
struct RPGAI_API FCombatPartySwitchSettings
{
	GENERATED_BODY()

	// Offsets in the outgoing character's ground frame. X is forward and Y is right.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat Party Switch", meta=(Units="cm"))
	FVector2D IncomingStartOffset = FVector2D(-180.0, -100.0);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat Party Switch", meta=(Units="cm"))
	FVector2D OutgoingEndOffset = FVector2D(-135.0, 125.0);

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat Party Switch", meta=(ClampMin="1.0", Units="cm"))
	float MaxProjectionDistance = 55.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat Party Switch", meta=(ClampMin="1.0", Units="cm"))
	float MaxHeightDifference = 48.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat Party Switch", meta=(ClampMin="1.0", Units="cm"))
	float ArrivalTolerance = 8.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat Party Switch", meta=(ClampMin="1.0", Units="cm/s"))
	float MoveSpeed = 440.0f;

	// Multiplier on engaged enemies' current actor time dilation during the handoff. One disables the effect.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat Party Switch", meta=(ClampMin="0.01", ClampMax="1.0"))
	float EnemyTimeScale = 0.35f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat Party Switch", meta=(ClampMin="0.0", Units="s"))
	float FadeOutDuration = 0.12f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat Party Switch", meta=(ClampMin="0.0", Units="s"))
	float FadeInDuration = 0.18f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat Party Switch", meta=(ClampMin="0.1", Units="s"))
	float Timeout = 3.0f;
};

USTRUCT(BlueprintType)
struct RPGAI_API FCombatPartySwitchContext
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Combat Party Switch")
	FGuid RequestId;

	UPROPERTY(BlueprintReadOnly, Category = "Combat Party Switch")
	TObjectPtr<ABaseCharacter> Outgoing = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "Combat Party Switch")
	TObjectPtr<ABaseCharacter> Incoming = nullptr;

	UPROPERTY(BlueprintReadOnly, Category = "Combat Party Switch")
	ECombatPartySwitchMode Mode = ECombatPartySwitchMode::Normal;

	UPROPERTY(BlueprintReadOnly, Category = "Combat Party Switch")
	ECombatPartySwitchReason Reason = ECombatPartySwitchReason::Manual;

	UPROPERTY(BlueprintReadOnly, Category = "Combat Party Switch")
	ECombatPartySwitchPhase Phase = ECombatPartySwitchPhase::FadeOut;

	UPROPERTY(BlueprintReadOnly, Category = "Combat Party Switch")
	FVector Anchor = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "Combat Party Switch")
	FVector IncomingStart = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "Combat Party Switch")
	FVector OutgoingEnd = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "Combat Party Switch")
	FVector IncomingEnd = FVector::ZeroVector;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnCombatPartySwitchPhaseChanged, const FCombatPartySwitchContext&, Context);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnCombatPartySwitchOpacityChanged, const FCombatPartySwitchContext&, Context, float, Opacity);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(
	FOnCombatPartySwitchFinished, const FCombatPartySwitchContext&, Context, ECombatPartySwitchResult, Result);
