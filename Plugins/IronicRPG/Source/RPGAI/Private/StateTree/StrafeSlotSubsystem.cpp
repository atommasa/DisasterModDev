// Copyright Ironic Studio. All Rights Reserved.
#include "StateTree/StrafeSlotSubsystem.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"

void UStrafeSlotSubsystem::Prune()
{
	const double Now = GetWorld()->GetTimeSeconds();
	Reservations.RemoveAll([Now](const FReservation& Item)
	{
		return !Item.Target.IsValid() || !Item.Owner.IsValid() || Item.ExpiresAt < Now;
	});
	LocalGoals.RemoveAll([Now](const FLocalGoal& Item) { return !Item.Owner.IsValid() || Item.ExpiresAt < Now; });
}

bool UStrafeSlotSubsystem::Reserve(AActor* Target, APawn* Owner, int32 Slot, const FVector& Position, float Radius)
{
	return ReserveInternal(Target, Owner, Slot, Position, Radius, false);
}

bool UStrafeSlotSubsystem::ReserveOccupied(AActor* Target, APawn* Owner, int32 Slot, float CapsuleRadius)
{
	return IsValid(Owner) && ReserveInternal(Target, Owner, Slot, Owner->GetActorLocation(), CapsuleRadius, true);
}

bool UStrafeSlotSubsystem::ReserveInternal(AActor* Target, APawn* Owner, int32 Slot, const FVector& Position, float Radius, bool bOccupied)
{
	Prune();
	if (!IsValid(Target) || !IsValid(Owner) || Target == Owner || Slot < 0 || Slot >= 8 || Position.ContainsNaN() || !FMath::IsFinite(Radius) || Radius <= 0.0f)
	{
		return false;
	}
	FReservation* Existing = nullptr;
	for (FReservation& Item : Reservations)
	{
		if (Item.Owner == Owner)
		{
			if (Item.Target == Target && Item.Slot == Slot) { Existing = &Item; }
			continue;
		}
		if ((!bOccupied && Item.Target == Target && Item.Slot == Slot) || FVector::DistSquared2D(Item.Position, Position) < FMath::Square(Item.Radius + Radius))
		{
			return false;
		}
	}
	if (!Existing) { Existing = &Reservations.AddDefaulted_GetRef(); }
	Existing->Target = Target;
	Existing->Owner = Owner;
	Existing->Slot = Slot;
	Existing->Position = Position;
	Existing->Radius = Radius;
	Existing->ExpiresAt = GetWorld()->GetTimeSeconds() + 2.0;
	return true;
}

void UStrafeSlotSubsystem::Release(APawn* Owner, int32 KeepSlot)
{
	if (KeepSlot == INDEX_NONE) { ReleaseLocalGoal(Owner); }
	Reservations.RemoveAll([Owner, KeepSlot](const FReservation& Item)
	{
		return Item.Owner == Owner && Item.Slot != KeepSlot;
	});
}

bool UStrafeSlotSubsystem::ReserveLocalGoal(APawn* Owner, const FVector& Position, float Radius)
{
	Prune();
	if (!IsValid(Owner) || Position.ContainsNaN() || !FMath::IsFinite(Radius) || Radius <= 0.0f) { return false; }
	FLocalGoal* Existing = nullptr;
	for (FLocalGoal& Item : LocalGoals)
	{
		if (Item.Owner == Owner) { Existing = &Item; continue; }
		if (FVector::DistSquared2D(Item.Position, Position) < FMath::Square(Item.Radius + Radius)) { return false; }
	}
	if (!Existing) { Existing = &LocalGoals.AddDefaulted_GetRef(); }
	Existing->Owner = Owner;
	Existing->Position = Position;
	Existing->Radius = Radius;
	Existing->ExpiresAt = GetWorld()->GetTimeSeconds() + 2.0;
	return true;
}

void UStrafeSlotSubsystem::ReleaseLocalGoal(APawn* Owner)
{
	LocalGoals.RemoveAll([Owner](const FLocalGoal& Item) { return Item.Owner == Owner; });
}

void UStrafeSlotSubsystem::Deinitialize()
{
	Reservations.Reset();
	LocalGoals.Reset();
	Super::Deinitialize();
}
