// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"

namespace UE::IronicRPG::Strafe
{
	inline constexpr int32 SlotCount = 8;
	inline FVector SlotDirection(int32 Slot)
	{
		const float Angle = 2.0f * PI * Slot / SlotCount;
		return FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.0f);
	}

	/** Independent hysteresis for holding an occupied slot and correcting its distance. */
	inline void UpdateCorrection(bool& bAngle, bool& bDistance, float Distance, float AngleError, float MinDistance, float MaxDistance,
		float StartAngle, float StopAngle, float Inset, bool bChangingSlot)
	{
		bAngle = AngleError > (bAngle || bChangingSlot ? StopAngle : StartAngle);
		const float Margin = FMath::Min(Inset, (MaxDistance - MinDistance) * 0.5f);
		bDistance = bDistance ? Distance < MinDistance + Margin || Distance > MaxDistance - Margin
			: Distance < MinDistance || Distance > MaxDistance;
	}

	/** Advance along a short arc with independently requested angular and radial correction. */
	inline FVector Step(const FVector& Position, const FVector& Center, int32 Slot, float MinDistance, float MaxDistance, float Travel,
		bool bCorrectAngle = true, bool bCorrectDistance = false)
	{
		const FVector Offset = Position - Center;
		const float Distance = Offset.Size2D();
		const float Preferred = (MinDistance + MaxDistance) * 0.5f;
		const float DesiredRadius = bCorrectDistance || Distance < MinDistance || Distance > MaxDistance ? Preferred : Distance;
		const float Radius = FMath::Max(1.0f, FMath::FInterpConstantTo(Distance, DesiredRadius, 1.0f, Travel));
		const float Angle = Distance > 1.0f ? FMath::Atan2(Offset.Y, Offset.X) : 2.0f * PI * Slot / SlotCount;
		const float DesiredAngle = bCorrectAngle ? 2.0f * PI * Slot / SlotCount : Angle;
		// Cap the chord angle so a lateral move cannot cut across the center of the ring.
		const float Limit = FMath::Min(FMath::DegreesToRadians(10.0f), Travel / FMath::Max(Radius, 1.0f));
		const float NextAngle = Angle + FMath::Clamp(FMath::FindDeltaAngleRadians(Angle, DesiredAngle), -Limit, Limit);
		return FVector(Center.X + FMath::Cos(NextAngle) * Radius, Center.Y + FMath::Sin(NextAngle) * Radius, Position.Z);
	}
}
