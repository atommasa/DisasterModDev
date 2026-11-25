// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/WorldSubsystem.h"
#include "StrafeSlotSubsystem.generated.h"

/** World-local reservations shared by all strafe tasks; no scene actors are created. */
UCLASS()
class UStrafeSlotSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()
public:
	bool Reserve(AActor* Target, APawn* Owner, int32 Slot, const FVector& Position, float Radius);
	// Current physical footprints may share an angular sector, but may never overlap each other.
	bool ReserveOccupied(AActor* Target, APawn* Owner, int32 Slot, float CapsuleRadius);
	void Release(APawn* Owner, int32 KeepSlot = INDEX_NONE);
	bool ReserveLocalGoal(APawn* Owner, const FVector& Position, float Radius);
	void ReleaseLocalGoal(APawn* Owner);
	virtual void Deinitialize() override;

private:
	struct FReservation
	{
		TWeakObjectPtr<AActor> Target;
		TWeakObjectPtr<APawn> Owner;
		int32 Slot = INDEX_NONE;
		FVector Position = FVector::ZeroVector;
		float Radius = 0.0f;
		double ExpiresAt = 0.0;
	};
	struct FLocalGoal
	{
		TWeakObjectPtr<APawn> Owner;
		FVector Position = FVector::ZeroVector;
		float Radius = 0.0f;
		double ExpiresAt = 0.0;
	};

private:
	void Prune();
	bool ReserveInternal(AActor* Target, APawn* Owner, int32 Slot, const FVector& Position, float Radius, bool bOccupied);

private:
	TArray<FReservation> Reservations;
	TArray<FLocalGoal> LocalGoals;
};
