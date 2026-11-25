// Copyright Ironic Studio. All Rights Reserved.
#include "Subsystems/ActionIntervalSubsystem.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

bool UActionIntervalSubsystem::DoesSupportWorldType(EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE || WorldType == EWorldType::GamePreview;
}

bool UActionIntervalSubsystem::IsValidActor(const AActor* Actor) const
{
	return IsValid(Actor) && !Actor->IsActorBeingDestroyed() && Actor->GetWorld() == GetWorld();
}

bool UActionIntervalSubsystem::IsIntervalReady(AActor* Actor, FGameplayTag IntervalTag) const
{
	if (!IsValidActor(Actor) || !IntervalTag.IsValid()) { return false; }
	const TMap<FGameplayTag, double>* Intervals = Deadlines.Find(Actor);
	const double* Deadline = Intervals ? Intervals->Find(IntervalTag) : nullptr;
	return !Deadline || GetWorld()->GetTimeSeconds() >= *Deadline;
}

float UActionIntervalSubsystem::GetIntervalRemainingTime(AActor* Actor, FGameplayTag IntervalTag) const
{
	if (!IsValidActor(Actor) || !IntervalTag.IsValid()) { return 0.0f; }
	const TMap<FGameplayTag, double>* Intervals = Deadlines.Find(Actor);
	const double* Deadline = Intervals ? Intervals->Find(IntervalTag) : nullptr;
	return Deadline ? static_cast<float>(FMath::Max(0.0, *Deadline - GetWorld()->GetTimeSeconds())) : 0.0f;
}

bool UActionIntervalSubsystem::TryStartInterval(AActor* Actor, FGameplayTag IntervalTag, float MinInterval, float MaxInterval)
{
	if (!FMath::IsFinite(MinInterval) || !FMath::IsFinite(MaxInterval) || MinInterval < 0.0f || MaxInterval < MinInterval
		|| !IsIntervalReady(Actor, IntervalTag)) { return false; }
	const float Duration = FMath::FRandRange(MinInterval, MaxInterval);
	// Reclaim this actor's expired channels when writing; read-only previews never modify storage.
	if (TMap<FGameplayTag, double>* Existing = Deadlines.Find(Actor))
	{
		for (auto It = Existing->CreateIterator(); It; ++It)
		{
			if (It.Value() <= GetWorld()->GetTimeSeconds()) { It.RemoveCurrent(); }
		}
	}
	if (Duration == 0.0f)
	{
		if (const TMap<FGameplayTag, double>* Existing = Deadlines.Find(Actor); Existing && Existing->IsEmpty()) { RemoveActor(Actor); }
		return true;
	}
	if (!Deadlines.Contains(Actor))
	{
		Actor->OnEndPlay.AddUniqueDynamic(this, &ThisClass::HandleActorEndPlay);
		Actor->OnDestroyed.AddUniqueDynamic(this, &ThisClass::HandleActorDestroyed);
	}
	Deadlines.FindOrAdd(Actor).Add(IntervalTag, GetWorld()->GetTimeSeconds() + static_cast<double>(Duration));
	return true;
}

bool UActionIntervalSubsystem::ResetInterval(AActor* Actor, FGameplayTag IntervalTag)
{
	if (!IsValidActor(Actor) || !IntervalTag.IsValid()) { return false; }
	TMap<FGameplayTag, double>* Intervals = Deadlines.Find(Actor);
	if (!Intervals || Intervals->Remove(IntervalTag) == 0) { return false; }
	if (Intervals->IsEmpty()) { RemoveActor(Actor); }
	return true;
}

int32 UActionIntervalSubsystem::ResetAllIntervals(AActor* Actor)
{
	if (!IsValidActor(Actor)) { return 0; }
	const TMap<FGameplayTag, double>* Intervals = Deadlines.Find(Actor);
	const int32 Count = Intervals ? Intervals->Num() : 0;
	RemoveActor(Actor);
	return Count;
}

void UActionIntervalSubsystem::UnbindActor(AActor* Actor)
{
	if (!IsValid(Actor)) { return; }
	Actor->OnEndPlay.RemoveDynamic(this, &ThisClass::HandleActorEndPlay);
	Actor->OnDestroyed.RemoveDynamic(this, &ThisClass::HandleActorDestroyed);
}

void UActionIntervalSubsystem::RemoveActor(AActor* Actor)
{
	Deadlines.Remove(Actor);
	UnbindActor(Actor);
}

void UActionIntervalSubsystem::HandleActorEndPlay(AActor* Actor, EEndPlayReason::Type EndPlayReason)
{
	RemoveActor(Actor);
}

void UActionIntervalSubsystem::HandleActorDestroyed(AActor* Actor)
{
	RemoveActor(Actor);
}

void UActionIntervalSubsystem::Deinitialize()
{
	for (const auto& Item : Deadlines) { UnbindActor(Item.Key.Get()); }
	Deadlines.Reset();
	Super::Deinitialize();
}
