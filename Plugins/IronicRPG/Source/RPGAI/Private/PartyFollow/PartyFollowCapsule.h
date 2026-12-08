// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "Components/CapsuleComponent.h"

namespace UE::IronicRPG::PartyFollow
{
	inline bool AreCapsulesOverlapping(const UCapsuleComponent& First, const UCapsuleComponent& Second, double Padding = 0.0)
	{
		const FVector FirstCenter = First.GetComponentLocation();
		const FVector SecondCenter = Second.GetComponentLocation();
		const FVector FirstAxis = First.GetUpVector() * First.GetScaledCapsuleHalfHeight_WithoutHemisphere();
		const FVector SecondAxis = Second.GetUpVector() * Second.GetScaledCapsuleHalfHeight_WithoutHemisphere();
		FVector ClosestFirst;
		FVector ClosestSecond;
		FMath::SegmentDistToSegmentSafe(FirstCenter - FirstAxis, FirstCenter + FirstAxis,
			SecondCenter - SecondAxis, SecondCenter + SecondAxis, ClosestFirst, ClosestSecond);
		const double ContactDistance = First.GetScaledCapsuleRadius() + Second.GetScaledCapsuleRadius() + Padding;
		return FVector::DistSquared(ClosestFirst, ClosestSecond) < FMath::Square(ContactDistance);
	}
}
