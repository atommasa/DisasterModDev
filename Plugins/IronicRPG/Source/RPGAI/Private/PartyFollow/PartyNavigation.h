// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "AIController.h"
#include "GameFramework/Pawn.h"
#include "NavigationSystem.h"
#include "NavFilters/NavigationQueryFilter.h"

namespace UE::IronicRPG::Party
{
	struct FNavigationQuery
	{
		explicit FNavigationQuery(const APawn& InPawn)
			: Pawn(InPawn), System(FNavigationSystem::GetCurrent<UNavigationSystemV1>(Pawn.GetWorld()))
		{
			if (!System) { return; }
			NavData = System->GetNavDataForProps(Pawn.GetNavAgentPropertiesRef(), Pawn.GetNavAgentLocation());
			if (!NavData) { return; }
			Controller = Cast<AAIController>(Pawn.GetController());
			Filter = UNavigationQueryFilter::GetQueryFilter(*NavData, Controller ? static_cast<const UObject*>(Controller) : &Pawn,
				Controller ? Controller->GetDefaultNavigationFilterClass() : nullptr);
		}

		bool Project(const FVector& Candidate, const FVector& Extent, double MaxAdjustment, FVector& Location) const
		{
			FNavLocation Projected;
			if (!NavData || !System->ProjectPointToNavigation(Candidate, Projected, Extent, NavData, Filter)
				|| FVector::Dist2D(Candidate, Projected.Location) > MaxAdjustment || FMath::Abs(Candidate.Z - Projected.Location.Z) > Extent.Z)
			{
				return false;
			}
			Location = Projected.Location;
			return true;
		}

		bool CanReach(const FVector& Start, const FVector& End, bool bRequireDirectPath) const
		{
			if (!NavData) { return false; }
			if (bRequireDirectPath)
			{
				FVector HitLocation;
				return !NavData->Raycast(Start, End, HitLocation, Filter, Controller);
			}
			FPathFindingQuery Query(&Pawn, *NavData, Start, End, Filter);
			Query.SetAllowPartialPaths(false).SetNavAgentProperties(Pawn.GetNavAgentPropertiesRef());
			return System->TestPathSync(Query, EPathFindingMode::Regular);
		}

	private:
		const APawn& Pawn;
		const UNavigationSystemV1* System = nullptr;
		const ANavigationData* NavData = nullptr;
		const AAIController* Controller = nullptr;
		FSharedConstNavQueryFilter Filter;
	};
}
