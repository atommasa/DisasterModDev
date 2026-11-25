// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "CombatTerritoryComponent.generated.h"

class ACombatTerritory;
class ARPGAIController;
struct FNavigationPath;

/** Opt-in enemy territory policy. Characters without this component retain their existing behavior. */
UCLASS(ClassGroup=(AI), meta=(BlueprintSpawnableComponent))
class RPGCORE_API UCombatTerritoryComponent : public UActorComponent
{
	GENERATED_BODY()
public:
	UCombatTerritoryComponent();
	virtual void BeginPlay() override;
	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

	/** Bind once at the character's initial position. Never rebind while chasing across overlapping spheres. */
	UFUNCTION(BlueprintCallable, Category="AI|Combat Territory")
	bool BindTerritory();

	UFUNCTION(BlueprintPure, Category="AI|Combat Territory")
	bool IsReturning() const;

	UFUNCTION(BlueprintPure, Category="AI|Combat Territory")
	FVector GetReturnLocation() const { return ReturnLocation; }

	bool CompleteReturn();
	void HandleEngagementChanged(const AActor* Previous, const AActor* Target);
	bool AllowsTarget(const AActor* Target) const;
	bool AllowsGoal(const FVector& Goal) const;
	bool AllowsPath(const FNavigationPath& Path, int32 StartIndex = 0) const;
	FVector ConstrainGoal(const FVector& Goal) const;
	static UCombatTerritoryComponent* Find(const AActor* Actor);
	static bool CanSelect(const AActor* Actor, const AActor* Target);
	static bool CanMoveTo(const AActor* Actor, const FVector& Goal);
	static FVector LimitGoal(const AActor* Actor, const FVector& Goal);

public:
	/** Optional explicit level reference. Without it, bind the unique highest-priority containing sphere. */
	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category="AI|Combat Territory")
	TObjectPtr<ACombatTerritory> Territory;

	/** Delay before returning when combat has no eligible target. Damage does not reset this timer. */
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Combat Territory", meta=(ClampMin="0.0", Units="s"))
	float ReturnDelay = 2.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="AI|Combat Territory", meta=(ClampMin="1.0", Units="cm"))
	float ReturnAcceptanceRadius = 80.0f;

private:
	ARPGAIController* GetAIController() const;
	void StartReturn();
	void NotifyChanged();

private:
	TWeakObjectPtr<ACombatTerritory> BoundTerritory;
	FVector ReturnLocation = FVector::ZeroVector;
	float NoTargetTime = 0.0f;
	bool bReturning = false;
	bool bReturnPending = false;
	TArray<TWeakObjectPtr<AActor>> LastEligibleTargets;
};
