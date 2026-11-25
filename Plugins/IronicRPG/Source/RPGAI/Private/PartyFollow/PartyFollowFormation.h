// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"

class AActor;
class UPartyCollaborationComponent;

namespace UE::IronicRPG::PartyFollow
{
	/** Configures a provisional formation; activation finalizes sides before normal following. */
	void ConfigureFormation(const AActor* Leader, TConstArrayView<AActor*> Members, bool bWaitForActivation);
	/** Assigns all follower sides together in the supplied shared lateral frame. */
	void AssignFormationSides(const AActor* Leader, TConstArrayView<UPartyCollaborationComponent*> Followers, const FVector& Right);
}
