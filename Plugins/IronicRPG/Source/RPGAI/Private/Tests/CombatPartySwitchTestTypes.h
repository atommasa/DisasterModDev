// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "Characters/BaseCharacter.h"
#include "PartyFollow/PartyCollaborationComponent.h"
#include "CombatPartySwitchTestTypes.generated.h"

UCLASS()
class UCombatPartySwitchTestObserver : public UObject
{
	GENERATED_BODY()

public:
	UFUNCTION()
	void ObservePhase(const FCombatPartySwitchContext& Context)
	{
		Phases.Add(Context.Phase);
		LastReason = Context.Reason;
		LastMode = Context.Mode;
		LastExit = Context.OutgoingEnd;
		if (Context.Phase == ECombatPartySwitchPhase::Move) { StagingLocation = Context.IncomingStart; }
		if (Context.Phase == ECombatPartySwitchPhase::Committed && Context.Incoming && Context.Outgoing)
		{
			if (auto* Party = Context.Incoming->FindComponentByClass<UPartyCollaborationComponent>())
			{
				FGuid ReentryId;
				Reentry = Party->RequestCombatPartySwitch(Context.Outgoing->GetId(), ECombatPartySwitchMode::Normal, ReentryId);
			}
			if (const auto* Party = Context.Outgoing->FindComponentByClass<UPartyCollaborationComponent>())
			{
				bOutgoingTickedAtCommit = Party->IsComponentTickEnabled();
			}
		}
	}

	UFUNCTION()
	void ObserveOpacity(const FCombatPartySwitchContext& Context, float Opacity)
	{
		OpacitySamples.Add(Opacity);
		if (Opacity == 0.0f && Context.Incoming) { LocationWhenFaded = Context.Incoming->GetActorLocation(); }
	}

	UFUNCTION()
	void ObserveFinish(const FCombatPartySwitchContext& Context, ECombatPartySwitchResult Result)
	{
		FinishedRequestId = Context.RequestId;
		Results.Add(Result);
	}

public:
	TArray<ECombatPartySwitchPhase> Phases;
	ECombatPartySwitchReason LastReason = ECombatPartySwitchReason::Manual;
	ECombatPartySwitchMode LastMode = ECombatPartySwitchMode::Normal;
	FVector LastExit = FVector::ZeroVector;
	TArray<float> OpacitySamples;
	TArray<ECombatPartySwitchResult> Results;
	FVector LocationWhenFaded = FVector::ZeroVector;
	FVector StagingLocation = FVector::ZeroVector;
	FGuid FinishedRequestId;
	ECombatPartySwitchRequestResult Reentry = ECombatPartySwitchRequestResult::Unavailable;
	bool bOutgoingTickedAtCommit = false;
};
