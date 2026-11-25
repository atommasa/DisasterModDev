// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "CombatTargetingTypes.generated.h"

UENUM(BlueprintType)
enum class ECombatCandidateSource : uint8 { ExplicitCandidates, NearbyOverlap };
UENUM(BlueprintType)
enum class ECombatTargetPreference : uint8 { None, Prefer, Require };
UENUM(BlueprintType)
enum class ECombatTargetRelation : uint8 { Hostile, Friendly, Any };
UENUM(BlueprintType)
enum class ECombatTargetQueryStatus : uint8 { Success, NoTarget, InvalidContext, InvalidProfile };

/** Player ranking only. Eligibility and search bounds always come from the ability profile. */
USTRUCT(BlueprintType)
struct RPGCORE_API FPlayerSoftTargetingSettings
{
	GENERATED_BODY()
public:
	bool IsConfigurationValid() const;
public:
	// Facing is an optional score, never a player acquisition cone.
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bUseActorFacing = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(ClampMin="0", EditCondition="bUseActorFacing"))
	float ActorFacingWeight = 1.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(ClampMin="0"))
	float ScreenCenterWeight = 4.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(ClampMin="0"))
	float DistanceWeight = 1.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bUseMoveInputBias = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(ClampMin="0", EditCondition="bUseMoveInputBias"))
	float MoveDirectionWeight = 16.0f;
	// Soft falloff: this perpendicular distance gives half the maximum direction score.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(ClampMin="1", Units="cm", EditCondition="bUseMoveInputBias"))
	float MoveDirectionDistanceScale = 100.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(ClampMin="0", ClampMax="0.99", EditCondition="bUseMoveInputBias"))
	float InputDeadZone = 0.2f;
	// Camera obstruction lowers rank; it cannot veto an otherwise eligible target.
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bPreferCameraLineOfSight = true;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(ClampMin="0", EditCondition="bPreferCameraLineOfSight"))
	float CameraVisibilityWeight = 4.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(EditCondition="bPreferCameraLineOfSight"))
	TEnumAsByte<ECollisionChannel> CameraLineOfSightChannel = ECC_Visibility;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(ClampMin="0.01", Units="s"))
	float UpdateInterval = 0.075f;
};

USTRUCT(BlueprintType)
struct RPGCORE_API FCombatTargetView
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bValid = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FVector Origin = FVector::ZeroVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FMatrix ViewProjection = FMatrix::Identity;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	float AspectRatio = 1.0f;
};

USTRUCT(BlueprintType)
struct RPGCORE_API FCombatTargetingContext
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TObjectPtr<AActor> SourceActor = nullptr;
	// LOS origin; range and height always use the source actor's center.
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FVector QueryOrigin = FVector::ZeroVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FVector AimDirection = FVector::ForwardVector;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	ECombatCandidateSource CandidateSource = ECombatCandidateSource::ExplicitCandidates;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TArray<TObjectPtr<AActor>> ExplicitCandidates;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	TObjectPtr<AActor> PreferredTarget = nullptr;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	ECombatTargetPreference PreferredPolicy = ECombatTargetPreference::None;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bDrawDebug = false;
	// Player ranking mode. Missing view data falls back to input and distance.
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bUsePlayerView = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FCombatTargetView View;
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FPlayerSoftTargetingSettings PlayerSettings;
	// World-space ground direction, using the same yaw conversion as character movement.
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FVector MoveIntentDirection = FVector::ZeroVector;
};

USTRUCT(BlueprintType)
struct RPGCORE_API FCombatTargetCandidate
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintReadOnly)
	TWeakObjectPtr<AActor> Actor;
	UPROPERTY(BlueprintReadOnly)
	FVector AimLocation = FVector::ZeroVector;
	UPROPERTY(BlueprintReadOnly)
	float Distance = 0.0f;
	UPROPERTY(BlueprintReadOnly)
	float Angle = 0.0f;
	UPROPERTY(BlueprintReadOnly)
	float Score = 0.0f;
	UPROPERTY(BlueprintReadOnly)
	float DirectionDistance = 0.0f;
};

USTRUCT(BlueprintType)
struct RPGCORE_API FCombatTargetingResult
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintReadOnly)
	ECombatTargetQueryStatus Status = ECombatTargetQueryStatus::NoTarget;
	UPROPERTY(BlueprintReadOnly)
	TArray<FCombatTargetCandidate> Candidates;
	UPROPERTY(BlueprintReadOnly)
	int32 EvaluatedActors = 0;
	UPROPERTY(BlueprintReadOnly)
	int32 LineTraces = 0;
};

USTRUCT(BlueprintType)
struct RPGCORE_API FAbilityAimAssistSettings
{
	GENERATED_BODY()
public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	bool bEnabled = false;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(ClampMin="1", Units="deg/s"))
	float DegreesPerSecond = 360.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(ClampMin="0", ClampMax="180", Units="deg"))
	float MaxCorrectionAngle = 60.0f;
	UPROPERTY(EditAnywhere, BlueprintReadWrite, meta=(ClampMin="0.01", Units="s"))
	float MaxDuration = 0.2f;
	// Optional earlier cutoff; matching effect-notify starts always close the window.
	UPROPERTY(EditAnywhere, BlueprintReadWrite)
	FGameplayTag StopEventTag;
};
