// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "AIController.h"
#include "Components/CapsuleComponent.h"
#include "GameFramework/Character.h"
#include "NavigationSystem.h"
#include "NavigationPath.h"
#include "StateTree/StrafeGeometry.h"

namespace UE::IronicRPG::Strafe
{
	inline bool ProjectCombatSlot(ACharacter* Character, AAIController& Controller, AActor* Target, int32 Slot,
		float Radius, float MinDistance, float MaxDistance, FVector& Out)
	{
		UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(Character->GetWorld());
		FNavLocation Projected;
		const FVector Desired = Target->GetActorLocation()
			+ UE::IronicRPG::Strafe::SlotDirection(Slot) * Radius;
		if (!Nav || !Nav->ProjectPointToNavigation(Desired, Projected, FVector(50.0f, 50.0f, 250.0f), &Character->GetNavAgentPropertiesRef()))
		{
			return false;
		}
		const float Distance = FVector::Dist2D(Projected.Location, Target->GetActorLocation());
		if (Distance < MinDistance || Distance > MaxDistance) { return false; }
		UNavigationPath* Path = Nav->FindPathToLocationSynchronously(Character->GetWorld(), Character->GetActorLocation(), Projected.Location, Character,
			Controller.GetDefaultNavigationFilterClass());
		if (!Path || !Path->IsValid() || Path->IsPartial()) { return false; }
		FCollisionQueryParams Params(SCENE_QUERY_STAT(StrafeSlot), false, Character);
		Params.AddIgnoredActor(Target);
		const UCapsuleComponent* Capsule = Character->GetCapsuleComponent();
		const FVector CapsuleCenter = Projected.Location + FVector(0.0f, 0.0f, Capsule->GetScaledCapsuleHalfHeight());
		if (Character->GetWorld()->OverlapBlockingTestByChannel(CapsuleCenter, FQuat::Identity, ECC_Pawn,
			FCollisionShape::MakeCapsule(Capsule->GetScaledCapsuleRadius(), Capsule->GetScaledCapsuleHalfHeight()), Params)) { return false; }
		Out = Projected.Location;
		return true;
	}
}
