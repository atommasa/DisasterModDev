// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "Characters/CombatSignalSubsystem.h"
#include "Controllers/EngagementSelectionContext.h"
#include "DataTypes/RPGId.h"
#include "PartyFollow/CombatPartySwitchTypes.h"
#include "PartyCollaborationComponent.generated.h"

class ABaseCharacter;
class ACharacter;
class ARPGPlayerController;
class UCombatComponent;
struct FActiveCombatPartySwitch;

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnPartyCombatSignalChanged);

UENUM(BlueprintType)
enum class EPartyFollowRole : uint8
{
	None,
	Leader,
	Follower
};

UENUM(BlueprintType)
enum class EPartyFollowSide : uint8
{
	Center,
	Left,
	Right
};

UENUM(BlueprintType)
enum class EPartyFollowState : uint8
{
	Following,
	/** Leader is idle and the follower is already inside an acceptable rest area. */
	Settled,
	Waiting,
	Avoiding
};

UENUM(BlueprintType)
enum class EPartyFollowTargetMode : uint8
{
	Move,
	Hold,
	Avoid,
	/** No safe new destination; keep the follow action alive and retry. */
	RetryNavigation
};

USTRUCT(BlueprintType)
struct RPGAI_API FPartyTrajectoryPoint
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Party Follow")
	FVector Location = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "Party Follow")
	FVector Tangent = FVector::ForwardVector;

	/** Continuous lateral frame for this segment, including sharp direction reversals. */
	UPROPERTY(BlueprintReadOnly, Category = "Party Follow")
	FVector LateralRight = FVector::RightVector;

	UPROPERTY(BlueprintReadOnly, Category = "Party Follow")
	float SegmentLength = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "Party Follow")
	float AccumulatedDistance = 0.0f;
};

USTRUCT(BlueprintType)
struct RPGAI_API FPartyFollowTarget
{
	GENERATED_BODY()

	UPROPERTY(BlueprintReadOnly, Category = "Party Follow")
	EPartyFollowTargetMode Mode = EPartyFollowTargetMode::Hold;

	/** The source accepted the current position as a resting area; movement may still be slowing down. */
	UPROPERTY(BlueprintReadOnly, Category = "Party Follow")
	bool bIsInRestArea = false;

	/** Final navigation-projected location that the movement task should move to. */
	UPROPERTY(BlueprintReadOnly, Category = "Party Follow")
	FVector Location = FVector::ZeroVector;

	/** Un-offset point sampled from the leader trajectory. */
	UPROPERTY(BlueprintReadOnly, Category = "Party Follow")
	FVector TrajectoryLocation = FVector::ZeroVector;

	UPROPERTY(BlueprintReadOnly, Category = "Party Follow")
	FVector TrajectoryTangent = FVector::ForwardVector;

	/** AppliedLateralOffset uses this frame, which may oppose the raw tangent's right vector. */
	UPROPERTY(BlueprintReadOnly, Category = "Party Follow")
	FVector TrajectoryRight = FVector::RightVector;

	UPROPERTY(BlueprintReadOnly, Category = "Party Follow")
	float AppliedLateralOffset = 0.0f;

	UPROPERTY(BlueprintReadOnly, Category = "Party Follow")
	bool bIsValid = false;

	UPROPERTY(Transient)
	TWeakObjectPtr<AActor> LeaderActor;

	UPROPERTY(Transient)
	uint32 ConfigurationRevision = 0;
};

/**
 * Maintains party combat clues independently of follow role and tick activity.
 * Records a recent trajectory while acting as the party leader and provides
 * navigation-projected follow targets while acting as a follower.
 *
 * Follow targets are consumed by the AI task. Combat party switching directs
 * both participants for the duration of an accepted switch.
 */
UCLASS(ClassGroup = (Party), meta = (BlueprintSpawnableComponent))
class RPGAI_API UPartyCollaborationComponent : public UActorComponent, public IEngagementSelectionContextProvider
{
	GENERATED_BODY()

public:
	UPartyCollaborationComponent();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void TickComponent(
		float DeltaTime,
		ELevelTick TickType,
		FActorComponentTickFunction* ThisTickFunction) override;

	/** Makes this character the trajectory source and starts a fresh trajectory. */
	UFUNCTION(BlueprintCallable, Category = "Party Follow")
	void SetAsLeader();

	/**
	 * Makes this character follow InLeaderActor.
	 * FollowOrder is stable within the party and determines the initial side and
	 * longitudinal spacing preference. When bInWaitForFormationActivation is
	 * true, a nearby follower keeps its current location until the leader has
	 * physically moved far enough to activate the newly assigned formation.
	 */
	UFUNCTION(BlueprintCallable, Category = "Party Follow")
	bool SetAsFollower(
		const AActor* InLeaderActor,
		int32 InFollowOrder,
		bool bInWaitForFormationActivation = false);

	UFUNCTION(BlueprintCallable, Category = "Party Follow")
	void DisablePartyFollow();

	/** Clears the current leader trajectory and seeds it at the owner location. */
	UFUNCTION(BlueprintCallable, Category = "Party Follow")
	void ResetTrajectory();

	/** Returns a target command only. This function never requests or applies movement. */
	UFUNCTION(BlueprintCallable, Category = "Party Follow")
	bool GetFollowTarget(FPartyFollowTarget& OutTarget);

	UFUNCTION(BlueprintPure, Category = "Party Follow")
	EPartyFollowRole GetFollowRole() const { return FollowRole; }

	UFUNCTION(BlueprintPure, Category = "Party Follow")
	EPartyFollowSide GetPreferredSide() const { return PreferredSide; }

	/** Sets the formation side retained until the next explicit formation assignment. */
	UFUNCTION(BlueprintCallable, Category = "Party Follow")
	void SetPreferredSide(EPartyFollowSide InPreferredSide);

	UFUNCTION(BlueprintPure, Category = "Party Follow")
	EPartyFollowState GetFollowState() const { return FollowState; }

	UFUNCTION(BlueprintPure, Category = "Party Follow")
	float GetDesiredFollowDistance() const;

	/** Cheap scheduling hint; does not resolve or change the follow target. */
	bool IsFollowLeaderMoving() const;

	/** Keeps the movement policy scoped to the active StateTree follow state. */
	void SetStateTreeFollowActive(bool bActive);
	bool IsNearFollowPlayer() const;

	/** Finalizes this formation once the new leader starts moving; retains the supplied longitudinal order. */
	void PrepareFormationActivation(TConstArrayView<UPartyCollaborationComponent*> Followers);

	float GetSideSelectionTieThreshold() const { return SideSelectionTieThreshold; }

	const TArray<FPartyTrajectoryPoint>& GetTrajectoryPoints() const
	{
		return TrajectoryPoints;
	}

public:
	UFUNCTION(BlueprintCallable, Category = "Combat Party Switch")
	ECombatPartySwitchRequestResult RequestCombatPartySwitch(
		UPARAM(meta=(IdType="Character")) FRPGId TargetId, ECombatPartySwitchMode Mode, FGuid& RequestId);

	// Special presentations can signal before or after the characters arrive.
	UFUNCTION(BlueprintCallable, Category = "Combat Party Switch")
	bool NotifyCombatPartySwitchPresentationReady(FGuid RequestId);

	UFUNCTION(BlueprintCallable, Category = "Combat Party Switch")
	bool CancelCombatPartySwitch(FGuid RequestId);

	UFUNCTION(BlueprintPure, Category = "Combat Party Switch")
	bool IsCombatPartySwitchParticipant() const;

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Combat Party Switch")
	FCombatPartySwitchSettings CombatPartySwitchSettings;

	UPROPERTY(BlueprintAssignable, Category = "Combat Party Switch")
	FOnCombatPartySwitchPhaseChanged OnCombatPartySwitchPhaseChanged;

	UPROPERTY(BlueprintAssignable, Category = "Combat Party Switch")
	FOnCombatPartySwitchOpacityChanged OnCombatPartySwitchOpacityChanged;

	UPROPERTY(BlueprintAssignable, Category = "Combat Party Switch")
	FOnCombatPartySwitchFinished OnCombatPartySwitchFinished;

private:
	friend class URPGAISubsystem;
	ECombatPartySwitchRequestResult RequestCombatPartySwitchInternal(FRPGId TargetId, ECombatPartySwitchMode Mode, FGuid& RequestId,
		ARPGPlayerController* DownedController = nullptr, FGuid DeathRequestId = FGuid());
	void TickCombatPartySwitch(float DeltaTime);
	void FinishCombatPartySwitch(ECombatPartySwitchResult Result);
	void PublishCombatPartySwitchPhase(const FActiveCombatPartySwitch& Switch);
	void PublishCombatPartySwitchOpacity(const FActiveCombatPartySwitch& Switch, float Opacity);
	void RefreshPartyTick();

private:
	TSharedPtr<FActiveCombatPartySwitch> ActiveCombatPartySwitch;
	bool bEndingPartyCollaboration = false;

public: // Party combat clues
	virtual void GetPartyCombatCandidates(TArray<AActor*>& OutCandidates) const override;
	virtual bool GetEngagementCombatSignal(ECombatSignalKind& Kind, AActor*& PartyMember, AActor*& HostileActor) const override
	{
		return TryGetCombatSignal(Kind, PartyMember, HostileActor);
	}

	UFUNCTION(BlueprintPure, Category = "Party Combat")
	bool TryGetCombatSignal(ECombatSignalKind& Kind, AActor*& PartyMember, AActor*& HostileActor) const;

	UFUNCTION(BlueprintCallable, Category = "Party Combat")
	void ClearCombatSignal();

	/** True while a living hostile in combat is engaging a living member of this owner's actual party. */
	UFUNCTION(BlueprintPure, Category = "Party Combat")
	bool IsActorThreateningParty(AActor* Candidate) const;

public: // Party combat clues
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Party Combat", meta=(ClampMin="0.0", Units="s"))
	float SignalMaxAge = 5.0f;

	UPROPERTY(BlueprintAssignable, Category = "Party Combat")
	FOnPartyCombatSignalChanged OnSignalChanged;

private: // Party combat clues
	void InitializeCombatAwareness();
	void ShutdownCombatAwareness();
	void HandleSignal(ECombatSignalKind Kind, AActor* Source, AActor* Target);
	void HandleCombatChanged(bool bInCombat);
	void NotifyStateTree();
	bool IsCurrentPartyMember(const ABaseCharacter* Actor) const;

private: // Party combat clues
	TWeakObjectPtr<UCombatComponent> BoundCombat;
	FDelegateHandle SignalSubscription;
	FDelegateHandle CombatSubscription;
	TWeakObjectPtr<AActor> SignalMember;
	TWeakObjectPtr<AActor> SignalHostile;
	ECombatSignalKind SignalKind = ECombatSignalKind::Damage;
	double SignalTime = -1.0;
	bool bHadHostileActor = false;

protected:
	void TickLeader(float DeltaTime);
	void ActivateFormationSides(const FVector& DepartureTangent);
	void RecordTrajectoryPoint(const FVector& Location);
	void TrimTrajectory();
	void InitializeFollowPreference(int32 InFollowOrder);
	void UpdateFollowerState(float DistanceToLeader, bool bLeaderIsStationary, bool bUseDistanceAvoidance);
	void SetFollowState(EPartyFollowState NewState);
	bool IsLeaderStationary() const;
	bool HasFormationActivated() const;
	bool TryBuildHoldTarget(FPartyFollowTarget& OutTarget) const;
	bool IsInsideSettledArea(
		const FVector& FollowTarget,
		const FVector& TrajectoryTangent,
		float DistanceToLeader) const;

	EPartyFollowSide RequestSideClaim(
		UPartyCollaborationComponent* Requester,
		EPartyFollowSide DesiredSide);
	void ReleaseSideClaim(UPartyCollaborationComponent* Requester);
	void ReleaseLeaderSideClaim();
	void RemoveInvalidSideClaims();

	bool TryGetLeaderTrajectoryLocation(FVector& OutLocation) const;
	bool BuildAvoidanceTarget(FVector& OutLocation) const;

	bool FindTrajectoryPointByDistance(
		float DistanceBehindLeader,
		FVector& OutLocation,
		FVector& OutTangent,
		FVector& OutRight) const;

	bool FindBestLateralLocation(
		const FVector& TrajectoryLocation,
		const FVector& TrajectoryRight,
		FVector& OutLocation,
		float& OutAppliedOffset);

	float ResolveReacquiredSideSign();

	virtual bool ProjectCandidateToNavigation(
		const FVector& Candidate,
		FVector& OutProjectedLocation) const;

private:
	ACharacter* RefreshPlayerPassage();
	bool TryBuildPlayerAvoidanceTarget(const ACharacter& Player, FPartyFollowTarget& OutTarget);
	bool ProjectFollowPosition(const FVector& Candidate, FVector& OutProjectedLocation, bool bRequireDirectPath) const;

private:
	bool bStateTreeFollowActive = false;
	FVector PlayerAvoidanceDirection = FVector::ZeroVector;

protected:
	TArray<TWeakObjectPtr<UPartyCollaborationComponent>> PendingFormationFollowers;
	FVector FormationDepartureTangent = FVector::ZeroVector;
	uint32 FollowConfigurationRevision = 0;
	FVector LatestTrajectoryLocation = FVector::ZeroVector;
	bool bHasLatestTrajectoryLocation = false;

protected:
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Party Follow")
	EPartyFollowRole FollowRole = EPartyFollowRole::None;

	UPROPERTY(Transient)
	TWeakObjectPtr<UPartyCollaborationComponent> LeaderComponent;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Party Follow")
	int32 FollowOrder = INDEX_NONE;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Party Follow")
	EPartyFollowSide PreferredSide = EPartyFollowSide::Center;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Party Follow")
	EPartyFollowState FollowState = EPartyFollowState::Waiting;

	/** Semantic side reserved on the leader. It may remain reserved while the actual offset is compressed. */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Party Follow")
	EPartyFollowSide ClaimedSide = EPartyFollowSide::Center;

	/** Formation slot sign: -1 left, +1 right in the continuous lateral frame. */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Party Follow")
	float CurrentLateralSideSign = 0.0f;

	UPROPERTY(Transient)
	bool bNeedsReacquireTarget = true;

	UPROPERTY(Transient)
	TWeakObjectPtr<UPartyCollaborationComponent> LeftSideClaim;

	UPROPERTY(Transient)
	TWeakObjectPtr<UPartyCollaborationComponent> RightSideClaim;

	UPROPERTY(Transient)
	bool bLeaderConsideredMoving = true;

	UPROPERTY(Transient)
	float LastLeaderMovementTime = 0.0f;

	/** Leader position from which movement activates a newly assigned formation. */
	UPROPERTY(Transient)
	FVector FormationActivationOrigin = FVector::ZeroVector;

	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Party Follow")
	bool bFormationActivated = false;

	/** Used after party construction or a controlled-character handoff. */
	UPROPERTY(VisibleInstanceOnly, BlueprintReadOnly, Category = "Party Follow")
	bool bWaitForFormationActivation = false;

	UPROPERTY(Transient, BlueprintReadOnly, Category = "Party Follow")
	TArray<FPartyTrajectoryPoint> TrajectoryPoints;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Party Follow|Trajectory", meta = (ClampMin = "1.0"))
	float TrajectorySampleDistance = 30.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Party Follow|Trajectory", meta = (ClampMin = "100.0"))
	float MaxTrajectoryLength = 2000.0f;

	/** A movement jump larger than this starts a new trajectory instead of connecting both positions. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Party Follow|Trajectory", meta = (ClampMin = "100.0"))
	float TrajectoryResetDistance = 800.0f;

	/** Leader locations are projected to the ground before being stored in the trajectory. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Party Follow|Trajectory")
	bool bProjectLeaderTrajectoryToNavigation = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Party Follow|Trajectory", meta = (ClampMin = "1.0"))
	FVector LeaderTrajectoryProjectionExtent = FVector(50.0f, 50.0f, 500.0f);

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Party Follow|Formation", meta = (ClampMin = "0.0"))
	float BaseFollowDistance = 160.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Party Follow|Formation", meta = (ClampMin = "0.0"))
	float FollowDistanceStep = 70.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Party Follow|Formation", meta = (ClampMin = "0.0"))
	float PreferredLateralDistance = 70.0f;

	/** Lateral separation below this value uses stable follow order when configuring a new formation. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Party Follow|Formation", meta = (ClampMin = "0.0"))
	float SideSelectionTieThreshold = 15.0f;

	/** Leader movement required before a newly assigned formation becomes active. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Party Follow|Formation Activation", meta = (ClampMin = "0.0"))
	float FormationActivationMoveDistance = 30.0f;

	/** Nearby followers hold until activation; distant followers may catch up immediately. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Party Follow|Formation Activation", meta = (ClampMin = "0.0"))
	float FormationActivationHoldMaxDistance = 340.0f;

	/** Speed below this value starts the leader idle grace period. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Party Follow|Settling", meta = (ClampMin = "0.0"))
	float LeaderStopSpeedThreshold = 10.0f;

	/** A settled leader becomes moving again once it reaches this speed. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Party Follow|Settling", meta = (ClampMin = "0.0"))
	float LeaderResumeSpeedThreshold = 40.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Party Follow|Settling", meta = (ClampMin = "0.0"))
	float LeaderSettleDelay = 0.35f;

	/** Allowed error along the trajectory before an idle follower must correct its position. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Party Follow|Settling", meta = (ClampMin = "1.0"))
	float IdleLongitudinalTolerance = 90.0f;

	/** Allowed error across the trajectory before an idle follower must correct its position. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Party Follow|Settling", meta = (ClampMin = "1.0"))
	float IdleLateralTolerance = 110.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Party Follow|Settling", meta = (ClampMin = "0.0"))
	float IdleMinLeaderDistance = 145.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Party Follow|Settling", meta = (ClampMin = "0.0"))
	float IdleMaxLeaderDistance = 340.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Party Follow|Distance", meta = (ClampMin = "0.0"))
	float AvoidanceEnterDistance = 80.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Party Follow|Distance", meta = (ClampMin = "0.0"))
	float AvoidanceExitDistance = 110.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Party Follow|Distance", meta = (ClampMin = "0.0"))
	float WaitingEnterDistance = 140.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Party Follow|Distance", meta = (ClampMin = "0.0"))
	float FollowResumeDistance = 220.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Party Follow|Navigation")
	bool bProjectTargetsToNavigation = true;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Party Follow|Navigation", meta = (ClampMin = "1.0"))
	FVector NavigationProjectionExtent = FVector(75.0f, 75.0f, 150.0f);

	/** Rejects a projection if NavMesh moves the candidate too far from its intended location. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Party Follow|Navigation", meta = (ClampMin = "0.0"))
	float MaxNavigationProjectionAdjustment = 100.0f;

#if WITH_EDITORONLY_DATA
	UPROPERTY(EditAnywhere, Category = "Party Follow|Debug")
	bool bDrawDebug = false;
#endif
};
