// Copyright Ironic Studio. All Rights Reserved.

#include "PartyFollow/PartyCollaborationComponent.h"

#include "AIController.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/PlayerController.h"
#include "Navigation/PathFollowingComponent.h"
#include "PartyFollow/PartyFollowCapsule.h"

namespace
{
	constexpr double PlayerLookAheadTime = 0.3;
	constexpr double MaxPlayerLookAhead = 250.0;
	constexpr double LanePadding = 12.0;
	constexpr double LaneExitPadding = 6.0;
	constexpr double SidestepPadding = 16.0;

	FVector GetPlayerMovementIntent(const ACharacter& Player)
	{
		if (Player.IsMoveInputIgnored() || !Player.GetCharacterMovement()->IsMovingOnGround()) { return FVector::ZeroVector; }

		// Movement input still identifies the intended route when a collision has stopped the player.
		const FVector PendingInput = Player.GetPendingMovementInputVector();
		const FVector Input = PendingInput.IsNearlyZero() ? Player.GetLastMovementInputVector() : PendingInput;
		return Input.GetClampedToMaxSize2D(1.0);
	}

	bool SweepPartyFollowCapsule(const UCapsuleComponent& Capsule, const FVector& End, FHitResult& Hit)
	{
		FCollisionQueryParams Params(SCENE_QUERY_STAT(PartyFollowSidestep), false, Capsule.GetOwner());
		FCollisionResponseParams Response;
		Capsule.InitSweepCollisionParams(Params, Response);
		return Capsule.GetWorld()->SweepSingleByChannel(Hit, Capsule.GetComponentLocation(), End, Capsule.GetComponentQuat(),
			Capsule.GetCollisionObjectType(), Capsule.GetCollisionShape(-0.5f), Params, Response);
	}
}

bool UPartyCollaborationComponent::IsNearFollowPlayer() const
{
	const UPartyCollaborationComponent* Leader = LeaderComponent.Get();
	const ACharacter* Player = Leader ? Cast<ACharacter>(Leader->GetOwner()) : nullptr;
	const ACharacter* Follower = Cast<ACharacter>(GetOwner());
	if (!bStateTreeFollowActive || !Player || !Follower || !Cast<APlayerController>(Player->GetController())) { return false; }

	const double Range = MaxPlayerLookAhead + LanePadding +
		Player->GetCapsuleComponent()->GetScaledCapsuleRadius() + Follower->GetCapsuleComponent()->GetScaledCapsuleRadius();
	return FVector::DistSquared(Player->GetActorLocation(), Follower->GetActorLocation()) <= FMath::Square(Range);
}

bool UPartyCollaborationComponent::TryBuildPlayerAvoidanceTarget(const ACharacter& Player, FPartyFollowTarget& OutTarget)
{
	const ACharacter* Follower = Cast<ACharacter>(GetOwner());
	if (!Follower) { return false; }

	const UCapsuleComponent& PlayerCapsule = *Player.GetCapsuleComponent();
	const UCapsuleComponent& FollowerCapsule = *Follower->GetCapsuleComponent();
	const FVector PlayerCenter = PlayerCapsule.GetComponentLocation();
	const FVector FollowerCenter = FollowerCapsule.GetComponentLocation();
	FVector PlayerToFollower = FollowerCenter - PlayerCenter;
	if (FMath::Abs(PlayerToFollower.Z) >= PlayerCapsule.GetScaledCapsuleHalfHeight() + FollowerCapsule.GetScaledCapsuleHalfHeight())
	{
		return false;
	}
	PlayerToFollower.Z = 0.0;

	const double LaneWidth = PlayerCapsule.GetScaledCapsuleRadius() + FollowerCapsule.GetScaledCapsuleRadius() + LanePadding;
	if (PlayerToFollower.SizeSquared() > FMath::Square(MaxPlayerLookAhead + LaneWidth + LaneExitPadding)) { return false; }

	const FVector Input = GetPlayerMovementIntent(Player);
	const FVector Direction = Input.GetSafeNormal2D();
	const double Clearance = LaneWidth + (FollowState == EPartyFollowState::Avoiding ? LaneExitPadding : 0.0);
	const bool bOverlapping = UE::IronicRPG::PartyFollow::AreCapsulesOverlapping(PlayerCapsule, FollowerCapsule);
	if (!bOverlapping)
	{
		if (Direction.IsNearlyZero() || FVector::DotProduct(PlayerToFollower, Direction) < 0.0) { return false; }
		double LookAhead = FMath::Min(MaxPlayerLookAhead, Player.GetCharacterMovement()->GetMaxSpeed() * Input.Size2D() * PlayerLookAheadTime);
		if (FMath::PointDistToSegmentSquared(PlayerToFollower, FVector::ZeroVector, Direction * LookAhead) >= FMath::Square(Clearance))
		{
			return false;
		}
		FHitResult PlayerHit;
		if (SweepPartyFollowCapsule(PlayerCapsule, PlayerCenter + Direction * LookAhead, PlayerHit))
		{
			LookAhead *= PlayerHit.Time;
			if (FMath::PointDistToSegmentSquared(PlayerToFollower, FVector::ZeroVector, Direction * LookAhead) >= FMath::Square(Clearance))
			{
				return false;
			}
		}
	}

	SetFollowState(EPartyFollowState::Avoiding);
	const AAIController* AI = Cast<AAIController>(Follower->GetController());
	const UPathFollowingComponent* PathFollowing = AI ? AI->GetPathFollowingComponent() : nullptr;
	const UCharacterMovementComponent& Movement = *Follower->GetCharacterMovement();
	if (!Movement.IsMovingOnGround() || (PathFollowing && PathFollowing->IsCurrentSegmentNavigationLink()))
	{
		OutTarget.Mode = EPartyFollowTargetMode::RetryNavigation;
		OutTarget.Location = FollowerCenter;
		OutTarget.bIsValid = true;
		return true;
	}

	FVector Right = Direction.IsNearlyZero() ? PlayerToFollower.GetSafeNormal2D() : FVector::CrossProduct(FVector::UpVector, Direction);
	if (Right.IsNearlyZero()) { Right = Player.GetActorRightVector().GetSafeNormal2D(); }
	const double LateralDistance = FVector::DotProduct(PlayerToFollower, Right);
	const double PriorSide = FVector::DotProduct(PlayerAvoidanceDirection, Right);
	double FirstSide = PreferredSide == EPartyFollowSide::Left ? -1.0 : 1.0;
	// The saved direction uses a unit-vector projection. LateralDistance is measured in centimeters.
	if (!FMath::IsNearlyZero(PriorSide, 0.1))
	{
		FirstSide = FMath::Sign(PriorSide);
	}
	else if (!FMath::IsNearlyZero(LateralDistance, 1.0))
	{
		FirstSide = FMath::Sign(LateralDistance);
	}
	const FVector Feet = Follower->GetNavAgentLocation();
	for (const double Side : { FirstSide, -FirstSide })
	{
		const FVector Candidate = Feet + Right * (Side * (LaneWidth + SidestepPadding) - LateralDistance);
		FVector Projected;
		if (!ProjectFollowPosition(Candidate, Projected, true) ||
			FMath::Abs(Projected.Z - Feet.Z) > Movement.MaxStepHeight ||
			FVector::DotProduct(Projected - PlayerCenter, Right) * Side < LaneWidth + LaneExitPadding + 6.0)
		{
			continue;
		}
		FHitResult Hit;
		if (SweepPartyFollowCapsule(FollowerCapsule, Projected + (FollowerCenter - Feet), Hit)) { continue; }

		PlayerAvoidanceDirection = Side * Right;
		OutTarget.Mode = EPartyFollowTargetMode::Avoid;
		OutTarget.Location = Projected;
		OutTarget.bIsValid = true;
		return true;
	}

	return TryBuildHoldTarget(OutTarget);
}
