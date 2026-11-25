// Copyright Ironic Studio. All Rights Reserved.
#include "PartyFollow/PartyFollowFormation.h"

#include "PartyFollow/PartyCollaborationComponent.h"
#include "GameFramework/Actor.h"

namespace UE::IronicRPG::PartyFollow
{
	void ConfigureFormation(const AActor* Leader, TConstArrayView<AActor*> Members, bool bWaitForActivation)
	{
		UPartyCollaborationComponent* LeaderFollow = IsValid(Leader) ? Leader->FindComponentByClass<UPartyCollaborationComponent>() : nullptr;
		if (!LeaderFollow) { return; }
		LeaderFollow->SetAsLeader();

		TArray<UPartyCollaborationComponent*> Followers;
		for (AActor* Member : Members)
		{
			if (!IsValid(Member) || Member == Leader || Member->GetWorld() != Leader->GetWorld()) { continue; }
			if (auto* Follow = Member->FindComponentByClass<UPartyCollaborationComponent>()) { Followers.AddUnique(Follow); }
		}
		// Keep longitudinal spacing independent from lateral assignment.
		Followers.StableSort([Leader](const UPartyCollaborationComponent& A, const UPartyCollaborationComponent& B)
		{
			return FVector::DistSquared(A.GetOwner()->GetActorLocation(), Leader->GetActorLocation())
				< FVector::DistSquared(B.GetOwner()->GetActorLocation(), Leader->GetActorLocation());
		});
		if (Followers.IsEmpty()) { return; }

		for (int32 Order = 0; Order < Followers.Num(); ++Order)
		{
			UPartyCollaborationComponent* Follow = Followers[Order];
			Follow->SetAsFollower(Leader, Order, bWaitForActivation);
		}
		AssignFormationSides(Leader, Followers, Leader->GetActorRightVector().GetSafeNormal2D());
		if (bWaitForActivation) { LeaderFollow->PrepareFormationActivation(Followers); }
	}

	void AssignFormationSides(const AActor* Leader, TConstArrayView<UPartyCollaborationComponent*> Followers, const FVector& Right)
	{
		if (Followers.IsEmpty()) { return; }
		const auto Lateral = [Leader, Right](const UPartyCollaborationComponent* Follow)
		{
			return FVector::DotProduct(Follow->GetOwner()->GetActorLocation() - Leader->GetActorLocation(), Right);
		};
		EPartyFollowSide FirstSide = Lateral(Followers[0]) >= 0.0f ? EPartyFollowSide::Right : EPartyFollowSide::Left;
		if (Followers.Num() == 2)
		{
			const float Difference = Lateral(Followers[0]) - Lateral(Followers[1]);
			const float TieThreshold = FMath::Max(Followers[0]->GetSideSelectionTieThreshold(), Followers[1]->GetSideSelectionTieThreshold());
			// Stable distance order resolves near-collinear ties without a per-frame side competition.
			FirstSide = Difference > FMath::Max(0.0f, TieThreshold) ? EPartyFollowSide::Right : EPartyFollowSide::Left;
		}
		for (int32 Order = 0; Order < Followers.Num(); ++Order)
		{
			const EPartyFollowSide Side = Order % 2 == 0 ? FirstSide
				: (FirstSide == EPartyFollowSide::Left ? EPartyFollowSide::Right : EPartyFollowSide::Left);
			Followers[Order]->SetPreferredSide(Side);
		}
	}
}
