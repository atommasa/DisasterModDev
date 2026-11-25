// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "AbilityApproachTypes.generated.h"

UENUM(BlueprintType)
enum class EAbilityApproachResult : uint8
{
	NotStarted, Active, Reached, Blocked, UnsafeGround, OutOfBudget, InsufficientTime,
	Expired, TargetInvalid, OwnershipLost, Stopped, InvalidSettings, Unsupported
};

USTRUCT(BlueprintType)
struct RPGCORE_API FAbilityApproachAssistSettings
{
	GENERATED_BODY()
public:
	bool IsConfigurationValid() const;
public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bEnabled = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(ClampMin="10", Units="cm"))
	float DesiredSurfaceGap = 50.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(ClampMin="1", Units="cm"))
	float MaxTravelDistance = 150.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(ClampMin="1", Units="cm/s"))
	float MaxSpeed = 1000.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(ClampMin="0.01", Units="s"))
	float MaxDuration = 0.15f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(ClampMin="0", ClampMax="180", Units="deg"))
	float MaxStartAngle = 45.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(ClampMin="0", Units="cm"))
	float TargetDriftLimit = 50.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(ClampMin="0", Units="cm"))
	float ArrivalTolerance = 5.0f;
	// Only enabled player approach-assisted abilities publish melee contact windows.
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bCoordinateMeleeContact = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(ClampMin="0.01", ClampMax="1", Units="s"))
	float ContactWindowDuration = 0.6f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(ClampMin="0.01", ClampMax="0.5", Units="s"))
	float ContactHoldDuration = 0.3f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FGameplayTag StopEventTag;
};

USTRUCT(BlueprintType)
struct RPGCORE_API FAbilityApproachStatus
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintReadOnly)
	EAbilityApproachResult Result = EAbilityApproachResult::NotStarted;
	UPROPERTY(BlueprintReadOnly)
	float TravelDistance = 0.0f;
};
