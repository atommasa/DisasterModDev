// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "Subsystems/WorldSubsystem.h"
#include "ActionIntervalSubsystem.generated.h"

/** World-local attempt intervals shared by StateTrees, Blueprint, and native callers. */
UCLASS(BlueprintType)
class RPGCORE_API UActionIntervalSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()
public:
	/** An unused or expired key is ready. Invalid actors, worlds, and tags are never ready. */
	UFUNCTION(BlueprintPure, Category = "Timing|Action Interval")
	bool IsIntervalReady(AActor* Actor, FGameplayTag IntervalTag) const;

	/** Returns zero for expired, unused, or invalid keys; use IsIntervalReady to validate readiness. */
	UFUNCTION(BlueprintPure, Category = "Timing|Action Interval", meta=(Units="s"))
	float GetIntervalRemainingTime(AActor* Actor, FGameplayTag IntervalTag) const;

	/** Starts only when ready. Rejected requests never extend the existing interval. Zero permits immediate reuse. */
	UFUNCTION(BlueprintCallable, Category = "Timing|Action Interval")
	bool TryStartInterval(AActor* Actor, FGameplayTag IntervalTag, float MinInterval = 1.0f, float MaxInterval = 1.0f);

	UFUNCTION(BlueprintCallable, Category = "Timing|Action Interval")
	bool ResetInterval(AActor* Actor, FGameplayTag IntervalTag);

	/** Removes all stored keys for this actor and returns their count. */
	UFUNCTION(BlueprintCallable, Category = "Timing|Action Interval")
	int32 ResetAllIntervals(AActor* Actor);

	virtual void Deinitialize() override;

protected:
	virtual bool DoesSupportWorldType(EWorldType::Type WorldType) const override;

private:
	bool IsValidActor(const AActor* Actor) const;
	void UnbindActor(AActor* Actor);
	void RemoveActor(AActor* Actor);

	UFUNCTION()
	void HandleActorEndPlay(AActor* Actor, EEndPlayReason::Type EndPlayReason);

	UFUNCTION()
	void HandleActorDestroyed(AActor* Actor);

private:
	// Absolute game-time deadlines; no per-key timer, tick, or strong actor reference is needed.
	TMap<TWeakObjectPtr<AActor>, TMap<FGameplayTag, double>> Deadlines;
};
