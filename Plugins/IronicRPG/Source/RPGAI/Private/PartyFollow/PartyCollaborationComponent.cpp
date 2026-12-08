// Copyright Ironic Studio. All Rights Reserved.

#include "PartyFollow/PartyCollaborationComponent.h"
#include "PartyFollow/PartyFollowFormation.h"
#include "PartyFollow/PartyNavigation.h"
#include "RPGAISubsystem.h"

#include "DrawDebugHelpers.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Character.h"
#include "NavigationSystem.h"
#include "AIController.h"
#include "GameFramework/Pawn.h"
#include "NavFilters/NavigationQueryFilter.h"


namespace
{
	FVector MakeContinuousTrajectoryRight(const FVector& Tangent, const FVector& PreviousRight)
	{
		const FVector Right = FVector::CrossProduct(FVector::UpVector, Tangent).GetSafeNormal();
		return FVector::DotProduct(Right, PreviousRight) < -UE_KINDA_SMALL_NUMBER ? -Right : Right;
	}
}

UPartyCollaborationComponent::UPartyCollaborationComponent()
{
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.bStartWithTickEnabled = false;
}

void UPartyCollaborationComponent::BeginPlay()
{
	Super::BeginPlay();
	InitializeCombatAwareness();

	RefreshPartyTick();
}

void UPartyCollaborationComponent::TickComponent(
	float DeltaTime,
	ELevelTick TickType,
	FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	if (ActiveCombatPartySwitch.IsValid())
	{
		TickCombatPartySwitch(DeltaTime);
	}
	else if (FollowRole == EPartyFollowRole::Leader && !IsCombatPartySwitchParticipant())
	{
		TickLeader(DeltaTime);
	}
}

void UPartyCollaborationComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	bEndingPartyCollaboration = true;
	FinishCombatPartySwitch(ECombatPartySwitchResult::Interrupted);
	SetStateTreeFollowActive(false);
	RefreshPlayerPassage();
	ShutdownCombatAwareness();
	ReleaseLeaderSideClaim();
	Super::EndPlay(EndPlayReason);
}

void UPartyCollaborationComponent::RefreshPartyTick()
{
	SetComponentTickEnabled(!bEndingPartyCollaboration && (FollowRole == EPartyFollowRole::Leader || ActiveCombatPartySwitch.IsValid()));
}

void UPartyCollaborationComponent::SetAsLeader()
{
	++FollowConfigurationRevision;
	ReleaseLeaderSideClaim();
	PendingFormationFollowers.Reset();
	FollowRole = EPartyFollowRole::Leader;
	LeaderComponent.Reset();
	FollowOrder = INDEX_NONE;
	PreferredSide = EPartyFollowSide::Center;
	FollowState = EPartyFollowState::Waiting;
	CurrentLateralSideSign = 0.0f;
	ClaimedSide = EPartyFollowSide::Center;
	bNeedsReacquireTarget = true;
	LeftSideClaim.Reset();
	RightSideClaim.Reset();
	bLeaderConsideredMoving = true;
	LastLeaderMovementTime = GetWorld() ? GetWorld()->GetTimeSeconds() : 0.0f;
	FormationActivationOrigin = GetOwner() ? GetOwner()->GetActorLocation() : FVector::ZeroVector;
	bFormationActivated = false;
	bWaitForFormationActivation = false;

	ResetTrajectory();
	RefreshPartyTick();
	RefreshPlayerPassage();
}

bool UPartyCollaborationComponent::SetAsFollower(
	const AActor* InLeaderActor,
	int32 InFollowOrder,
	bool bInWaitForFormationActivation)
{
	UPartyCollaborationComponent* InLeaderComponent = InLeaderActor
		? InLeaderActor->FindComponentByClass<UPartyCollaborationComponent>()
		: nullptr;

	if (!InLeaderComponent || InLeaderComponent == this)
	{
		return false;
	}

	ReleaseLeaderSideClaim();

	++FollowConfigurationRevision;
	PendingFormationFollowers.Reset();
	FormationDepartureTangent = FVector::ZeroVector;
	FollowRole = EPartyFollowRole::Follower;
	LeaderComponent = InLeaderComponent;
	TrajectoryPoints.Reset();
	InitializeFollowPreference(InFollowOrder);
	FollowState = EPartyFollowState::Following;
	CurrentLateralSideSign = 0.0f;
	ClaimedSide = EPartyFollowSide::Center;
	bNeedsReacquireTarget = true;
	bWaitForFormationActivation = bInWaitForFormationActivation;
	LeftSideClaim.Reset();
	RightSideClaim.Reset();

	RefreshPartyTick();
	PlayerAvoidanceDirection = FVector::ZeroVector;
	RefreshPlayerPassage();
	return true;
}

void UPartyCollaborationComponent::DisablePartyFollow()
{
	++FollowConfigurationRevision;
	ReleaseLeaderSideClaim();
	PendingFormationFollowers.Reset();
	FormationDepartureTangent = FVector::ZeroVector;
	FollowRole = EPartyFollowRole::None;
	LeaderComponent.Reset();
	TrajectoryPoints.Reset();
	FollowOrder = INDEX_NONE;
	PreferredSide = EPartyFollowSide::Center;
	FollowState = EPartyFollowState::Waiting;
	CurrentLateralSideSign = 0.0f;
	ClaimedSide = EPartyFollowSide::Center;
	bNeedsReacquireTarget = true;
	bFormationActivated = false;
	bWaitForFormationActivation = false;
	LeftSideClaim.Reset();
	RightSideClaim.Reset();
	RefreshPartyTick();
	RefreshPlayerPassage();
}

void UPartyCollaborationComponent::ResetTrajectory()
{
	FormationDepartureTangent = FVector::ZeroVector;
	TrajectoryPoints.Reset();
	bHasLatestTrajectoryLocation = false;

	FVector TrajectoryLocation;
	if (TryGetLeaderTrajectoryLocation(TrajectoryLocation))
	{
		LatestTrajectoryLocation = TrajectoryLocation;
		bHasLatestTrajectoryLocation = true;
		RecordTrajectoryPoint(TrajectoryLocation);
	}
}

void UPartyCollaborationComponent::SetStateTreeFollowActive(bool bActive)
{
	if (bStateTreeFollowActive == bActive) { return; }
	bStateTreeFollowActive = bActive;
	if (!bActive) { PlayerAvoidanceDirection = FVector::ZeroVector; }
}

ACharacter* UPartyCollaborationComponent::RefreshPlayerPassage()
{
	UWorld* World = GetWorld();
	URPGAISubsystem* AI = World ? World->GetSubsystem<URPGAISubsystem>() : nullptr;
	const UPartyCollaborationComponent* Leader = LeaderComponent.Get();
	ACharacter* Player = !bEndingPartyCollaboration && FollowRole == EPartyFollowRole::Follower && Leader && Leader->FollowRole == EPartyFollowRole::Leader
		? Cast<ACharacter>(Leader->GetOwner()) : nullptr;
	if (AI && AI->SetFollowPlayerPassage(*this, Player)) { return Player; }
	PlayerAvoidanceDirection = FVector::ZeroVector;
	return nullptr;
}

bool UPartyCollaborationComponent::GetFollowTarget(FPartyFollowTarget& OutTarget)
{
	OutTarget = FPartyFollowTarget();
	const ACharacter* PassagePlayer = bStateTreeFollowActive ? RefreshPlayerPassage() : nullptr;

	if (FollowRole != EPartyFollowRole::Follower || IsCombatPartySwitchParticipant())
	{
		return false;
	}

	const UPartyCollaborationComponent* Leader = LeaderComponent.Get();
	if (!Leader || Leader->FollowRole != EPartyFollowRole::Leader)
	{
		return false;
	}

	const AActor* Owner = GetOwner();
	const AActor* LeaderOwner = Leader->GetOwner();
	if (!Owner || !LeaderOwner)
	{
		return false;
	}

	OutTarget.LeaderActor = const_cast<AActor*>(LeaderOwner);
	OutTarget.ConfigurationRevision = FollowConfigurationRevision;
	auto RetryNavigation = [&OutTarget, Owner]()
	{
		OutTarget.Mode = EPartyFollowTargetMode::RetryNavigation;
		OutTarget.Location = Owner->GetActorLocation();
		OutTarget.bIsValid = true;
		return true;
	};

	const float DistanceToLeader = FVector::Dist2D(
		Owner->GetActorLocation(),
		LeaderOwner->GetActorLocation());

	if (PassagePlayer)
	{
		if (TryBuildPlayerAvoidanceTarget(*PassagePlayer, OutTarget)) { return true; }
		if (FollowState == EPartyFollowState::Avoiding)
		{
			SetFollowState(DistanceToLeader < FollowResumeDistance ? EPartyFollowState::Waiting : EPartyFollowState::Following);
		}
		PlayerAvoidanceDirection = FVector::ZeroVector;
	}

	if (bWaitForFormationActivation)
	{
		if (Leader->HasFormationActivated())
		{
			bWaitForFormationActivation = false;
			SetFollowState(EPartyFollowState::Following);
			bNeedsReacquireTarget = true;
		}
		else if ((PassagePlayer || DistanceToLeader > AvoidanceEnterDistance) &&
			DistanceToLeader <= FormationActivationHoldMaxDistance)
		{
			SetFollowState(EPartyFollowState::Waiting);
			return TryBuildHoldTarget(OutTarget);
		}
		else if (DistanceToLeader > FormationActivationHoldMaxDistance)
		{
			// A separated party member must still be allowed to catch up even if
			// the newly assigned formation has not been activated yet.
			bWaitForFormationActivation = false;
			SetFollowState(EPartyFollowState::Following);
		}
	}

	const bool bLeaderIsStationary = Leader->IsLeaderStationary();
	UpdateFollowerState(DistanceToLeader, bLeaderIsStationary, !PassagePlayer);

	if (FollowState == EPartyFollowState::Waiting)
	{
		return TryBuildHoldTarget(OutTarget);
	}

	if (FollowState == EPartyFollowState::Avoiding)
	{
		OutTarget.Mode = EPartyFollowTargetMode::Avoid;
		OutTarget.Location = Owner->GetActorLocation();
		if (!BuildAvoidanceTarget(OutTarget.Location))
		{
			return RetryNavigation();
		}
		OutTarget.bIsValid = true;

#if WITH_EDITORONLY_DATA
		if (bDrawDebug && GetWorld())
		{
			DrawDebugSphere(GetWorld(), OutTarget.Location, 16.0f, 12, FColor::Red, false, 0.25f);
		}
#endif

		return true;
	}

	FVector TrajectoryLocation;
	FVector TrajectoryTangent;
	FVector TrajectoryRight;
	if (!Leader->FindTrajectoryPointByDistance(
		GetDesiredFollowDistance(),
		TrajectoryLocation,
		TrajectoryTangent,
		TrajectoryRight))
	{
		return RetryNavigation();
	}

	FVector FinalLocation;
	float AppliedOffset = 0.0f;
	if (!FindBestLateralLocation(TrajectoryLocation, TrajectoryRight, FinalLocation, AppliedOffset))
	{
		// Compress to single file and search only a bounded part of the recorded route.
		bool bFoundFallback = false;
		for (const float DistanceAdjustment : { 60.0f, -60.0f, 120.0f, -120.0f })
		{
			FVector CandidateLocation;
			FVector CandidateTangent;
			FVector CandidateRight;
			if (Leader->FindTrajectoryPointByDistance(FMath::Max(0.0f, GetDesiredFollowDistance() + DistanceAdjustment),
				CandidateLocation, CandidateTangent, CandidateRight) && ProjectCandidateToNavigation(CandidateLocation, FinalLocation) &&
				FVector::Dist2D(FinalLocation, LeaderOwner->GetActorLocation()) >= WaitingEnterDistance)
			{
				TrajectoryLocation = CandidateLocation;
				TrajectoryTangent = CandidateTangent;
				TrajectoryRight = CandidateRight;
				bFoundFallback = true;
				break;
			}
		}
		if (!bFoundFallback) { return RetryNavigation(); }
	}

	if (bLeaderIsStationary &&
		IsInsideSettledArea(FinalLocation, TrajectoryTangent, DistanceToLeader))
	{
		SetFollowState(EPartyFollowState::Settled);
		OutTarget.bIsInRestArea = true;
		OutTarget.Mode = EPartyFollowTargetMode::Hold;
		OutTarget.Location = Owner->GetActorLocation();
		OutTarget.TrajectoryLocation = TrajectoryLocation;
		OutTarget.TrajectoryTangent = TrajectoryTangent;
		OutTarget.TrajectoryRight = TrajectoryRight;
		OutTarget.AppliedLateralOffset = AppliedOffset;
		OutTarget.bIsValid = true;

#if WITH_EDITORONLY_DATA
		if (bDrawDebug && GetWorld())
		{
			DrawDebugSphere(GetWorld(), OutTarget.Location, 18.0f, 12, FColor::Cyan, false, 0.25f);
		}
#endif

		return true;
	}

	if (FollowState == EPartyFollowState::Settled)
	{
		SetFollowState(EPartyFollowState::Following);
	}

	OutTarget.Location = FinalLocation;
	OutTarget.Mode = EPartyFollowTargetMode::Move;
	OutTarget.TrajectoryLocation = TrajectoryLocation;
	OutTarget.TrajectoryTangent = TrajectoryTangent;
	OutTarget.TrajectoryRight = TrajectoryRight;
	OutTarget.AppliedLateralOffset = AppliedOffset;
	OutTarget.bIsValid = true;

#if WITH_EDITORONLY_DATA
	if (bDrawDebug && GetWorld())
	{
		DrawDebugSphere(GetWorld(), TrajectoryLocation, 10.0f, 12, FColor::Blue, false, 0.25f);
		DrawDebugSphere(GetWorld(), FinalLocation, 14.0f, 12, FColor::Green, false, 0.25f);
		DrawDebugLine(GetWorld(), TrajectoryLocation, FinalLocation, FColor::Cyan, false, 0.25f, 0, 1.5f);
	}
#endif

	return true;
}

bool UPartyCollaborationComponent::IsFollowLeaderMoving() const
{
	const UPartyCollaborationComponent* Leader = LeaderComponent.Get();
	return FollowRole == EPartyFollowRole::Follower && Leader && Leader->FollowRole == EPartyFollowRole::Leader && !Leader->IsLeaderStationary();
}

float UPartyCollaborationComponent::GetDesiredFollowDistance() const
{
	if (FollowOrder < 0)
	{
		return BaseFollowDistance;
	}

	return BaseFollowDistance + FollowOrder * FollowDistanceStep;
}

void UPartyCollaborationComponent::SetPreferredSide(EPartyFollowSide InPreferredSide)
{
	ReleaseLeaderSideClaim();
	PreferredSide = InPreferredSide;

	if (InPreferredSide == EPartyFollowSide::Left)
	{
		CurrentLateralSideSign = -1.0f;
	}
	else if (InPreferredSide == EPartyFollowSide::Right)
	{
		CurrentLateralSideSign = 1.0f;
	}
	else
	{
		CurrentLateralSideSign = 0.0f;
	}

	bNeedsReacquireTarget = true;
}

void UPartyCollaborationComponent::PrepareFormationActivation(TConstArrayView<UPartyCollaborationComponent*> Followers)
{
	PendingFormationFollowers.Reset();
	if (FollowRole != EPartyFollowRole::Leader || bFormationActivated) { return; }
	for (UPartyCollaborationComponent* Follow : Followers)
	{
		if (IsValid(Follow) && Follow->FollowRole == EPartyFollowRole::Follower && Follow->LeaderComponent.Get() == this)
		{
			PendingFormationFollowers.AddUnique(Follow);
		}
	}
}

void UPartyCollaborationComponent::ActivateFormationSides(const FVector& DepartureTangent)
{
	if (PendingFormationFollowers.IsEmpty() || DepartureTangent.IsNearlyZero()) { return; }

	FormationDepartureTangent = DepartureTangent;
	const FVector Right = FVector::CrossProduct(FVector::UpVector, DepartureTangent).GetSafeNormal2D();
	// Replace the provisional facing frame, including short history accumulated during the hold.
	// Preserve recorded locations and lengths; later reversals continue using the established frame.
	if (!TrajectoryPoints.IsEmpty())
	{
		TrajectoryPoints[0].Tangent = DepartureTangent;
		TrajectoryPoints[0].LateralRight = Right;
		for (int32 Index = 1; Index < TrajectoryPoints.Num(); ++Index)
		{
			TrajectoryPoints[Index].LateralRight =
				MakeContinuousTrajectoryRight(TrajectoryPoints[Index].Tangent, TrajectoryPoints[Index - 1].LateralRight);
		}
	}

	TArray<UPartyCollaborationComponent*> Followers;
	for (const TWeakObjectPtr<UPartyCollaborationComponent>& WeakFollow : PendingFormationFollowers)
	{
		UPartyCollaborationComponent* Follow = WeakFollow.Get();
		if (Follow && Follow->FollowRole == EPartyFollowRole::Follower && Follow->LeaderComponent.Get() == this)
		{
			Followers.Add(Follow);
		}
	}
	LeftSideClaim.Reset();
	RightSideClaim.Reset();
	UE::IronicRPG::PartyFollow::AssignFormationSides(GetOwner(), Followers, Right);
	for (UPartyCollaborationComponent* Follow : Followers)
	{
		// Distant followers may already be catching up using the provisional formation.
		++Follow->FollowConfigurationRevision;
	}
	PendingFormationFollowers.Reset();
}

void UPartyCollaborationComponent::TickLeader(float DeltaTime)
{
	const AActor* Owner = GetOwner();
	const float CurrentTime = GetWorld() ? GetWorld()->GetTimeSeconds() : LastLeaderMovementTime + DeltaTime;
	const float Speed = Owner ? Owner->GetVelocity().Size2D() : 0.0f;

	if (!bFormationActivated && Owner &&
		FVector::Dist2D(Owner->GetActorLocation(), FormationActivationOrigin) >= FormationActivationMoveDistance)
	{
		ActivateFormationSides((Owner->GetActorLocation() - FormationActivationOrigin).GetSafeNormal2D());
		bFormationActivated = true;
	}

	if (bLeaderConsideredMoving)
	{
		if (Speed > LeaderStopSpeedThreshold)
		{
			LastLeaderMovementTime = CurrentTime;
		}
		else if (CurrentTime - LastLeaderMovementTime >= LeaderSettleDelay)
		{
			bLeaderConsideredMoving = false;
		}
	}
	else if (Speed >= LeaderResumeSpeedThreshold)
	{
		bLeaderConsideredMoving = true;
		LastLeaderMovementTime = CurrentTime;
	}

	FVector CurrentLocation;
	if (!TryGetLeaderTrajectoryLocation(CurrentLocation))
	{
		return;
	}

	LatestTrajectoryLocation = CurrentLocation;
	bHasLatestTrajectoryLocation = true;

	if (TrajectoryPoints.IsEmpty())
	{
		RecordTrajectoryPoint(CurrentLocation);
		return;
	}

	const FVector LastLocation = TrajectoryPoints.Last().Location;
	const float DistanceFromLastPoint = FVector::Dist2D(CurrentLocation, LastLocation);

	if (DistanceFromLastPoint >= TrajectoryResetDistance)
	{
		ResetTrajectory();
		return;
	}

	if (DistanceFromLastPoint >= TrajectorySampleDistance)
	{
		RecordTrajectoryPoint(CurrentLocation);
	}

#if WITH_EDITORONLY_DATA
	if (bDrawDebug && GetWorld())
	{
		for (int32 Index = 1; Index < TrajectoryPoints.Num(); ++Index)
		{
			DrawDebugLine(
				GetWorld(),
				TrajectoryPoints[Index - 1].Location,
				TrajectoryPoints[Index].Location,
				FColor::Yellow,
				false,
				0.0f,
				0,
				2.0f);
		}
	}
#endif
}

void UPartyCollaborationComponent::RecordTrajectoryPoint(const FVector& Location)
{
	FPartyTrajectoryPoint NewPoint;
	NewPoint.Location = Location;

	if (TrajectoryPoints.IsEmpty())
	{
		NewPoint.Tangent = !FormationDepartureTangent.IsNearlyZero() ? FormationDepartureTangent
			: (GetOwner() ? GetOwner()->GetActorForwardVector().GetSafeNormal2D() : FVector::ForwardVector);
		NewPoint.LateralRight = MakeContinuousTrajectoryRight(NewPoint.Tangent, FVector::ZeroVector);
	}
	else
	{
		const FPartyTrajectoryPoint& PreviousPoint = TrajectoryPoints.Last();
		const FVector Segment = Location - PreviousPoint.Location;

		NewPoint.SegmentLength = Segment.Size2D();
		NewPoint.Tangent = Segment.GetSafeNormal2D();
		NewPoint.AccumulatedDistance =
			PreviousPoint.AccumulatedDistance + NewPoint.SegmentLength;

		if (NewPoint.Tangent.IsNearlyZero())
		{
			NewPoint.Tangent = PreviousPoint.Tangent;
		}
		NewPoint.LateralRight = MakeContinuousTrajectoryRight(NewPoint.Tangent, PreviousPoint.LateralRight);
	}

	TrajectoryPoints.Add(NewPoint);
	TrimTrajectory();
}

void UPartyCollaborationComponent::TrimTrajectory()
{
	int32 RemoveCount = 0;

	while (RemoveCount < TrajectoryPoints.Num() - 1)
	{
		const float RemainingLength =
			TrajectoryPoints.Last().AccumulatedDistance
			- TrajectoryPoints[RemoveCount].AccumulatedDistance;

		if (RemainingLength <= MaxTrajectoryLength)
		{
			break;
		}

		++RemoveCount;
	}

	if (RemoveCount > 0)
	{
		TrajectoryPoints.RemoveAt(0, RemoveCount, EAllowShrinking::No);
	}
}

void UPartyCollaborationComponent::InitializeFollowPreference(int32 InFollowOrder)
{
	FollowOrder = FMath::Max(0, InFollowOrder);
	PreferredSide = FollowOrder % 2 == 0
		? EPartyFollowSide::Left
		: EPartyFollowSide::Right;
}

bool UPartyCollaborationComponent::FindTrajectoryPointByDistance(
	float DistanceBehindLeader,
	FVector& OutLocation,
	FVector& OutTangent,
	FVector& OutRight) const
{
	if (TrajectoryPoints.IsEmpty())
	{
		return false;
	}

	const FPartyTrajectoryPoint& LastPoint = TrajectoryPoints.Last();
	float RemainingDistance = FMath::Max(0.0f, DistanceBehindLeader);
	const float TailLength = bHasLatestTrajectoryLocation ? FVector::Dist2D(LatestTrajectoryLocation, LastPoint.Location) : 0.0f;
	if (TailLength > UE_SMALL_NUMBER)
	{
		if (RemainingDistance <= TailLength)
		{
			OutLocation = FMath::Lerp(LatestTrajectoryLocation, LastPoint.Location, RemainingDistance / TailLength);
			OutTangent = (LatestTrajectoryLocation - LastPoint.Location).GetSafeNormal2D();
			OutRight = MakeContinuousTrajectoryRight(OutTangent, LastPoint.LateralRight);
			return true;
		}
		RemainingDistance -= TailLength;
	}
	if (TrajectoryPoints.Num() == 1 || RemainingDistance <= 0.0f)
	{
		OutLocation = LastPoint.Location;
		OutTangent = LastPoint.Tangent;
		OutRight = LastPoint.LateralRight;
		return true;
	}

	for (int32 Index = TrajectoryPoints.Num() - 1; Index > 0; --Index)
	{
		const FPartyTrajectoryPoint& CurrentPoint = TrajectoryPoints[Index];
		const FPartyTrajectoryPoint& PreviousPoint = TrajectoryPoints[Index - 1];
		const float SegmentLength = CurrentPoint.SegmentLength;

		if (SegmentLength <= UE_SMALL_NUMBER)
		{
			continue;
		}

		if (RemainingDistance <= SegmentLength)
		{
			const float Alpha = RemainingDistance / SegmentLength;
			OutLocation = FMath::Lerp(CurrentPoint.Location, PreviousPoint.Location, Alpha);
			OutTangent = (CurrentPoint.Location - PreviousPoint.Location).GetSafeNormal2D();
			OutRight = CurrentPoint.LateralRight;
			return true;
		}

		RemainingDistance -= SegmentLength;
	}

	// The trajectory has not grown to the requested distance yet.
	OutLocation = TrajectoryPoints[0].Location;
	OutTangent = TrajectoryPoints[0].Tangent;
	OutRight = TrajectoryPoints[0].LateralRight;
	return true;
}

bool UPartyCollaborationComponent::FindBestLateralLocation(
	const FVector& TrajectoryLocation,
	const FVector& TrajectoryRight,
	FVector& OutLocation,
	float& OutAppliedOffset)
{
	const FVector Right = TrajectoryRight.GetSafeNormal2D();

	float SideSign = CurrentLateralSideSign;
	if (bNeedsReacquireTarget || FMath::IsNearlyZero(SideSign))
	{
		SideSign = ResolveReacquiredSideSign();
	}

	const float PreferredOffset = PreferredLateralDistance * SideSign;
	// Keep the semantic side reservation even when a narrow NavMesh forces the
	// physical offset toward the center. Crossing to the other side here would
	// bypass the leader's side ownership and could make followers overlap.
	const TArray<float, TInlineAllocator<3>> CandidateOffsets =
	{
		PreferredOffset,
		PreferredOffset * 0.5f,
		0.0f
	};

	for (const float CandidateOffset : CandidateOffsets)
	{
		const FVector CandidateLocation = TrajectoryLocation + Right * CandidateOffset;
		FVector ProjectedLocation;

		if (ProjectCandidateToNavigation(CandidateLocation, ProjectedLocation))
		{
			OutLocation = ProjectedLocation;
			OutAppliedOffset = CandidateOffset;

			if (!FMath::IsNearlyZero(CandidateOffset))
			{
				CurrentLateralSideSign = FMath::Sign(CandidateOffset);
			}

			bNeedsReacquireTarget = false;
			return true;
		}
	}

	return false;
}

float UPartyCollaborationComponent::ResolveReacquiredSideSign()
{
	// The formation policy assigns both sides together. A local nearest-side test
	// would let update order overwrite that assignment when both members start on one side.
	const EPartyFollowSide DesiredSide = PreferredSide == EPartyFollowSide::Left ? EPartyFollowSide::Left : EPartyFollowSide::Right;
	UPartyCollaborationComponent* Leader = LeaderComponent.Get();
	const EPartyFollowSide GrantedSide = Leader ? Leader->RequestSideClaim(this, DesiredSide) : DesiredSide;
	ClaimedSide = GrantedSide;
	return GrantedSide == EPartyFollowSide::Left ? -1.0f : 1.0f;
}

bool UPartyCollaborationComponent::ProjectCandidateToNavigation(
	const FVector& Candidate,
	FVector& OutProjectedLocation) const
{
	return ProjectFollowPosition(Candidate, OutProjectedLocation, false);
}

bool UPartyCollaborationComponent::ProjectFollowPosition(const FVector& Candidate, FVector& OutProjectedLocation, bool bRequireDirectPath) const
{
	if (!bProjectTargetsToNavigation && !bRequireDirectPath)
	{
		OutProjectedLocation = Candidate;
		return true;
	}

	const APawn* Pawn = Cast<APawn>(GetOwner());
	if (!Pawn) { return false; }
	const UE::IronicRPG::Party::FNavigationQuery Navigation(*Pawn);
	FVector Projected;
	if (!Navigation.Project(Candidate, NavigationProjectionExtent, MaxNavigationProjectionAdjustment, Projected)
		|| !Navigation.CanReach(Pawn->GetNavAgentLocation(), Projected, bRequireDirectPath))
	{
		return false;
	}
	OutProjectedLocation = Projected;
	return true;
}

void UPartyCollaborationComponent::UpdateFollowerState(float DistanceToLeader, bool bLeaderIsStationary, bool bUseDistanceAvoidance)
{
	if (bUseDistanceAvoidance && DistanceToLeader <= AvoidanceEnterDistance && FollowState != EPartyFollowState::Avoiding)
	{
		SetFollowState(EPartyFollowState::Avoiding);
		return;
	}
	switch (FollowState)
	{
	case EPartyFollowState::Following:
		if (DistanceToLeader <= WaitingEnterDistance)
		{
			SetFollowState(EPartyFollowState::Waiting);
		}
		break;

	case EPartyFollowState::Settled:
		if (DistanceToLeader <= WaitingEnterDistance)
		{
			SetFollowState(EPartyFollowState::Waiting);
		}
		else if (!bLeaderIsStationary)
		{
			SetFollowState(EPartyFollowState::Following);
		}
		break;

	case EPartyFollowState::Waiting:
		if (DistanceToLeader >= FollowResumeDistance)
		{
			SetFollowState(EPartyFollowState::Following);
		}
		break;

	case EPartyFollowState::Avoiding:
		if (DistanceToLeader >= FollowResumeDistance)
		{
			SetFollowState(EPartyFollowState::Following);
		}
		else if (DistanceToLeader >= AvoidanceExitDistance)
		{
			SetFollowState(EPartyFollowState::Waiting);
		}
		break;
	}
}

void UPartyCollaborationComponent::SetFollowState(EPartyFollowState NewState)
{
	if (FollowState == NewState)
	{
		return;
	}

	FollowState = NewState;

	// Release the active claim during a close pass. Reacquisition uses the
	// assigned formation side rather than competing for the nearest side again.
	if (NewState == EPartyFollowState::Waiting ||
		NewState == EPartyFollowState::Avoiding)
	{
		ReleaseLeaderSideClaim();
		bNeedsReacquireTarget = true;
	}
}

bool UPartyCollaborationComponent::IsLeaderStationary() const
{
	return FollowRole == EPartyFollowRole::Leader && !bLeaderConsideredMoving;
}

bool UPartyCollaborationComponent::HasFormationActivated() const
{
	return FollowRole == EPartyFollowRole::Leader && bFormationActivated;
}

bool UPartyCollaborationComponent::TryBuildHoldTarget(FPartyFollowTarget& OutTarget) const
{
	const AActor* Owner = GetOwner();
	if (!Owner)
	{
		return false;
	}

	OutTarget.Mode = EPartyFollowTargetMode::Hold;
	OutTarget.Location = Owner->GetActorLocation();
	OutTarget.bIsValid = true;

#if WITH_EDITORONLY_DATA
	if (bDrawDebug && GetWorld())
	{
		DrawDebugSphere(GetWorld(), OutTarget.Location, 16.0f, 12, FColor::Magenta, false, 0.25f);
	}
#endif

	return true;
}

bool UPartyCollaborationComponent::IsInsideSettledArea(
	const FVector& FollowTarget,
	const FVector& TrajectoryTangent,
	float DistanceToLeader) const
{
	if (DistanceToLeader < IdleMinLeaderDistance || DistanceToLeader > IdleMaxLeaderDistance)
	{
		return false;
	}

	const AActor* Owner = GetOwner();
	if (!Owner)
	{
		return false;
	}

	FVector Tangent = TrajectoryTangent.GetSafeNormal2D();
	if (Tangent.IsNearlyZero())
	{
		Tangent = FVector::ForwardVector;
	}

	const FVector Right = FVector::CrossProduct(FVector::UpVector, Tangent).GetSafeNormal();
	const FVector Error = Owner->GetActorLocation() - FollowTarget;
	const float LongitudinalRatio = FMath::Abs(FVector::DotProduct(Error, Tangent)) /
		FMath::Max(IdleLongitudinalTolerance, 1.0f);
	const float LateralRatio = FMath::Abs(FVector::DotProduct(Error, Right)) /
		FMath::Max(IdleLateralTolerance, 1.0f);

	// An ellipse avoids the sharp corners produced by two independent tolerances.
	return FMath::Square(LongitudinalRatio) + FMath::Square(LateralRatio) <= 1.0f;
}

EPartyFollowSide UPartyCollaborationComponent::RequestSideClaim(
	UPartyCollaborationComponent* Requester,
	EPartyFollowSide DesiredSide)
{
	if (FollowRole != EPartyFollowRole::Leader || !Requester)
	{
		return DesiredSide;
	}

	RemoveInvalidSideClaims();

	if (LeftSideClaim.Get() == Requester)
	{
		LeftSideClaim.Reset();
	}
	if (RightSideClaim.Get() == Requester)
	{
		RightSideClaim.Reset();
	}

	const EPartyFollowSide SafeDesiredSide = DesiredSide == EPartyFollowSide::Center
		? EPartyFollowSide::Left
		: DesiredSide;
	const EPartyFollowSide OtherSide = SafeDesiredSide == EPartyFollowSide::Left
		? EPartyFollowSide::Right
		: EPartyFollowSide::Left;

	auto IsAvailable = [this](EPartyFollowSide Side)
	{
		return Side == EPartyFollowSide::Left
			? !LeftSideClaim.IsValid()
			: !RightSideClaim.IsValid();
	};

	EPartyFollowSide GrantedSide = SafeDesiredSide;
	if (!IsAvailable(GrantedSide) && IsAvailable(OtherSide))
	{
		GrantedSide = OtherSide;
	}

	if (GrantedSide == EPartyFollowSide::Left)
	{
		LeftSideClaim = Requester;
	}
	else
	{
		RightSideClaim = Requester;
	}

	return GrantedSide;
}

void UPartyCollaborationComponent::ReleaseSideClaim(UPartyCollaborationComponent* Requester)
{
	if (LeftSideClaim.Get() == Requester)
	{
		LeftSideClaim.Reset();
	}
	if (RightSideClaim.Get() == Requester)
	{
		RightSideClaim.Reset();
	}
}

void UPartyCollaborationComponent::ReleaseLeaderSideClaim()
{
	if (UPartyCollaborationComponent* Leader = LeaderComponent.Get())
	{
		Leader->ReleaseSideClaim(this);
	}
	ClaimedSide = EPartyFollowSide::Center;
}

void UPartyCollaborationComponent::RemoveInvalidSideClaims()
{
	if (!LeftSideClaim.IsValid())
	{
		LeftSideClaim.Reset();
	}
	if (!RightSideClaim.IsValid())
	{
		RightSideClaim.Reset();
	}
}

bool UPartyCollaborationComponent::TryGetLeaderTrajectoryLocation(FVector& OutLocation) const
{
	const AActor* Owner = GetOwner();
	if (!Owner)
	{
		return false;
	}

	const FVector OwnerLocation = Owner->GetActorLocation();
	if (!bProjectLeaderTrajectoryToNavigation)
	{
		OutLocation = OwnerLocation;
		return true;
	}

	UWorld* World = GetWorld();
	const UNavigationSystemV1* NavigationSystem = World
		? FNavigationSystem::GetCurrent<UNavigationSystemV1>(World)
		: nullptr;

	if (!NavigationSystem)
	{
		return false;
	}

	FNavLocation ProjectedLocation;
	if (!NavigationSystem->ProjectPointToNavigation(
		OwnerLocation,
		ProjectedLocation,
		LeaderTrajectoryProjectionExtent))
	{
		// While jumping over an area without NavMesh, keep the previous valid point.
		return false;
	}

	OutLocation = ProjectedLocation.Location;
	return true;
}

bool UPartyCollaborationComponent::BuildAvoidanceTarget(FVector& OutLocation) const
{
	const AActor* Owner = GetOwner();
	const UPartyCollaborationComponent* Leader = LeaderComponent.Get();
	const AActor* LeaderOwner = Leader ? Leader->GetOwner() : nullptr;

	if (!Owner || !LeaderOwner)
	{
		return false;
	}

	const FVector OwnerLocation = Owner->GetActorLocation();
	const FVector LeaderLocation = LeaderOwner->GetActorLocation();

	FVector AwayDirection = (OwnerLocation - LeaderLocation).GetSafeNormal2D();
	if (AwayDirection.IsNearlyZero())
	{
		AwayDirection = -LeaderOwner->GetActorForwardVector().GetSafeNormal2D();
	}

	for (const float Angle : { 0.0f, 45.0f, -45.0f, 90.0f, -90.0f })
	{
		FVector Candidate = LeaderLocation + AwayDirection.RotateAngleAxis(Angle, FVector::UpVector) * AvoidanceExitDistance;
		Candidate.Z = OwnerLocation.Z;
		if (ProjectCandidateToNavigation(Candidate, OutLocation) &&
			FVector::Dist2D(OutLocation, LeaderLocation) >= AvoidanceExitDistance - 1.0f)
		{
			return true;
		}
	}
	return false;
}
