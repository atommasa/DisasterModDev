// Copyright Ironic Studio. All Rights Reserved.
#include "Characters/BaseCharacter.h"
#include "Controllers/RPGPlayerController.h"

FCombatTargetingContext ABaseCharacter::BuildAbilityTargetingContext_Implementation() const
{
	FCombatTargetingContext Context;
	Context.SourceActor = const_cast<ABaseCharacter*>(this);
	Context.QueryOrigin = GetActorLocation();
	Context.AimDirection = GetActorForwardVector();
	Context.CandidateSource = ECombatCandidateSource::NearbyOverlap;
	if (auto* Player = Cast<ARPGPlayerController>(GetController())) { Player->BuildPlayerTargetingContext(Context); }
	return Context;
}
