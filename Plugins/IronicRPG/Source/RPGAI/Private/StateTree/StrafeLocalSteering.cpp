// Copyright Ironic Studio. All Rights Reserved.
#include "StateTree/StrafeLocalSteering.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/Character.h"
#include "Engine/World.h"
#include "Engine/OverlapResult.h"
#include "StateTree/StrafeSlotSubsystem.h"

namespace UE::IronicRPG::Strafe
{
	bool FindLocalGoal(ACharacter& Character, AActor& Target, const FVector& PreferredGoal, float MinDistance, float Travel, float Padding,
		TFunctionRef<bool(const FVector&, FVector&)> Project, FVector& OutGoal, TFunction<bool(const FVector&)> AllowsGoal)
	{
		const FVector Start = Character.GetActorLocation();
		const UCapsuleComponent* Capsule = Character.GetCapsuleComponent();
		const float Radius = Capsule->GetScaledCapsuleRadius();
		const float HalfHeight = Capsule->GetScaledCapsuleHalfHeight();
		FCollisionQueryParams BaseParams(SCENE_QUERY_STAT(StrafeLocalGoal), false, &Character);
		BaseParams.AddIgnoredActor(&Target);
		TArray<FOverlapResult> Overlaps;
		Character.GetWorld()->OverlapMultiByObjectType(Overlaps, Start, FQuat::Identity, FCollisionObjectQueryParams(ECC_Pawn),
			FCollisionShape::MakeSphere(Radius + Travel + Padding + 100.0f), BaseParams);
		TArray<ACharacter*> Peers;
		FVector Separation = FVector::ZeroVector;
		bool bCrowded = false;
		for (const FOverlapResult& Overlap : Overlaps)
		{
			ACharacter* Peer = Cast<ACharacter>(Overlap.GetActor());
			if (!Peer || Peers.Contains(Peer) || Peer->GetCapsuleComponent()->GetCollisionResponseToChannel(ECC_Pawn) != ECR_Block) { continue; }
			if (FMath::Abs(Start.Z - Peer->GetActorLocation().Z) >= HalfHeight + Peer->GetCapsuleComponent()->GetScaledCapsuleHalfHeight()) { continue; }
			Peers.Add(Peer);
			FVector Away = Start - Peer->GetActorLocation();
			Away.Z = 0.0f;
			const float Distance = Away.Size();
			const float Clearance = Radius + Peer->GetCapsuleComponent()->GetScaledCapsuleRadius() + Padding;
			if (Distance >= Clearance + 2.0f) { continue; }
			bCrowded = true;
			// Stable opposite directions also allow recovery from coincident spawn positions.
			if (Distance < 0.1f) { Away = Character.GetUniqueID() < Peer->GetUniqueID() ? FVector::RightVector : -FVector::RightVector; }
			Separation += Away.GetSafeNormal() * (Clearance + 2.0f - Distance);
		}
		// Opposing neighbours can cancel the sum without providing any usable standing space.
		if (bCrowded && Separation.IsNearlyZero())
		{
			Separation = (Start - Target.GetActorLocation()).GetSafeNormal2D();
			if (Separation.IsNearlyZero()) { Separation = FVector::ForwardVector; }
		}
		const float RecoveryTravel = bCrowded ? FMath::Max(Travel, Radius * 2.0f + Padding) : Travel;
		UStrafeSlotSubsystem* Slots = Character.GetWorld()->GetSubsystem<UStrafeSlotSubsystem>();
		const auto IsSafe = [&](const FVector& Requested, FVector& Projected)
		{
			if (!Project(Requested, Projected) || Projected.ContainsNaN()) { return false; }
			if (AllowsGoal && !AllowsGoal(Projected)) { return false; }
			FVector Move = Projected - Start;
			Move.Z = 0.0f;
			const FVector ToTarget = FVector(Target.GetActorLocation().X - Start.X, Target.GetActorLocation().Y - Start.Y, 0.0f);
			const float ClosestAlpha = Move.IsNearlyZero() ? 0.0f : FMath::Clamp(FVector::DotProduct(ToTarget, Move) / Move.SizeSquared(), 0.0f, 1.0f);
			const float MinimumAllowed = FMath::Min(MinDistance, ToTarget.Size());
			if ((ToTarget - Move * ClosestAlpha).Size() < MinimumAllowed - 0.1f) { return false; }
			FCollisionQueryParams Params = BaseParams;
			for (const ACharacter* Peer : Peers)
			{
				FVector Away = Start - Peer->GetActorLocation();
				Away.Z = 0.0f;
				const float ContactDistance = Radius + Peer->GetCapsuleComponent()->GetScaledCapsuleRadius();
				const float StartDistance = Away.Size();
				const float EndDistance = FVector::Dist2D(Projected, Peer->GetActorLocation());
				if (bCrowded && EndDistance < StartDistance - 0.1f) { return false; }
				// Ignore only a starting contact that this segment moves monotonically away from.
				// CharacterMovement retains physical collision and depenetration during execution.
				if (StartDistance <= ContactDistance + 2.0f && EndDistance > StartDistance + 1.0f
					&& (StartDistance < 0.1f || FVector::DotProduct(Move, Away) > 0.0f)) { Params.AddIgnoredActor(Peer); }
			}
			FHitResult Hit;
			return !Character.GetWorld()->SweepSingleByChannel(Hit, Start, Projected, FQuat::Identity, ECC_Pawn,
				FCollisionShape::MakeCapsule(FMath::Max(1.0f, Radius - 2.0f), FMath::Max(1.0f, HalfHeight - 2.0f)), Params)
				&& Slots->ReserveLocalGoal(&Character, Projected, Radius + Padding * 0.5f);
		};
		if (bCrowded && IsSafe(Start + Separation.GetSafeNormal() * RecoveryTravel, OutGoal)) { return true; }
		if (!bCrowded && IsSafe(PreferredGoal, OutGoal)) { return true; }
		const FVector PreferredDirection = (PreferredGoal - Start).GetSafeNormal2D();
		const FVector BaseDirection = bCrowded ? Separation.GetSafeNormal() : PreferredDirection;
		if (BaseDirection.IsNearlyZero()) { return IsSafe(Start, OutGoal); }
		for (float Angle : { 45.0f, -45.0f, 90.0f, -90.0f, 135.0f, -135.0f, 180.0f })
		{
			if (IsSafe(Start + BaseDirection.RotateAngleAxis(Angle, FVector::UpVector) * RecoveryTravel, OutGoal)) { return true; }
		}
		return false;
	}
}
