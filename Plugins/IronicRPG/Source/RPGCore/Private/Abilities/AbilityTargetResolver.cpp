// Copyright Ironic Studio. All Rights Reserved.


#include "Abilities/AbilityTargetResolver.h"
#include "Engine/World.h"
#include "Engine/LatentActionManager.h"
#include "TimerManager.h"

UWorld* UAbilityTargetResolver::GetWorld() const
{
	if (HasAllFlags(RF_ClassDefaultObject))
	{
		return nullptr;
	}

	return GetOuter()->GetWorld();
}

void UAbilityTargetResolver::StartResolveTargets(AActor* SourceActor)
{
	Source = SourceActor;

	StartResolveTargetsEvent();
}

void UAbilityTargetResolver::EndResolveTargets()
{
	EndResolveTargetsEvent();

	// Blueprint cleanup still owns external subscriptions. Native cleanup covers
	// timers and latent actions owned by the resolver object, including work
	// scheduled by the End event itself.
	if (UWorld* World = GetWorld())
	{
		World->GetTimerManager().ClearAllTimersForObject(this);
		World->GetLatentActionManager().RemoveActionsForObject(this);
	}
	Source.Reset();
}
