// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"
#include "GameplayTagContainer.h"
#include "EnemyGroup.generated.h"

class UCombatComponent;
class UAbilitySystemComponent;
class AEnemyGroup;

USTRUCT(BlueprintType)
struct RPGCORE_API FEnemyGroupProgress
{
	GENERATED_BODY()
public:
	UPROPERTY(BlueprintReadOnly, Category="Enemy Group")
	int32 PlannedCount = 0;
	UPROPERTY(BlueprintReadOnly, Category="Enemy Group")
	int32 RegisteredCount = 0;
	UPROPERTY(BlueprintReadOnly, Category="Enemy Group")
	int32 DefeatedCount = 0;
	UPROPERTY(BlueprintReadOnly, Category="Enemy Group")
	bool bRegistrationComplete = false;
	UPROPERTY(BlueprintReadOnly, Category="Enemy Group")
	bool bHasMissingMembers = false;
	UPROPERTY(BlueprintReadOnly, Category="Enemy Group")
	bool bUnavailable = false;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FEnemyGroupChanged, AEnemyGroup*, Group);

// An explicit, world-local encounter roster. Destroying or unloading an enemy never counts as defeating it.
UCLASS(BlueprintType, Blueprintable)
class RPGCORE_API AEnemyGroup : public AActor
{
	GENERATED_BODY()
public:
	AEnemyGroup();
	// Resolves only an already loaded actor in the requested world, including its PIE copy.
	static AEnemyGroup* ResolveReference(const TSoftObjectPtr<AEnemyGroup>& Reference, const UWorld* World);
	virtual void Destroyed() override;
	UFUNCTION(BlueprintCallable, Category="Enemy Group")
	FGuid ReserveEnemy();
	// A reservation can be fulfilled after registration is sealed. Repeated registration of the same actor is idempotent.
	UFUNCTION(BlueprintCallable, Category="Enemy Group")
	FGuid RegisterEnemy(AActor* Enemy, FGuid Reservation = FGuid());
	UFUNCTION(BlueprintCallable, Category="Enemy Group")
	bool FailEnemyReservation(FGuid Reservation);
	UFUNCTION(BlueprintCallable, Category="Enemy Group")
	bool CompleteEnemyRegistration();
	UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="Enemy Group")
	FEnemyGroupProgress GetGroupProgress();
	UFUNCTION(BlueprintPure, Category="Enemy Group")
	FString GetLastDiagnostic() const { return LastDiagnostic; }

public:
	UPROPERTY(EditInstanceOnly, BlueprintReadOnly, Category="Enemy Group")
	TArray<TSoftObjectPtr<AActor>> PlacedEnemies;
	// Enable for Spawner/LS sources, then reserve members and explicitly complete registration.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Enemy Group", meta=(ExposeOnSpawn="true"))
	bool bAllowFutureEnemies = false;
	UPROPERTY(BlueprintAssignable, Category="Enemy Group")
	FEnemyGroupChanged OnGroupChanged;

protected:
	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

private:
	void InitializeRoster();
	void RefreshMembers();
	void NotifyChanged();
	void ReleaseSubscriptions();
	void CloseGroup();
	void HandleTagsChanged(FGameplayTag Tag, int32 Count);
	UFUNCTION()
	void HandleEnemyEndPlay(AActor* Enemy, EEndPlayReason::Type Reason);

private:
	struct FMember
	{
		TWeakObjectPtr<AActor> Enemy;
		TWeakObjectPtr<UCombatComponent> Combat;
		TWeakObjectPtr<UAbilitySystemComponent> AbilitySystem;
		FGuid InstanceId;
		FDelegateHandle AvailabilityHandle;
		FDelegateHandle TagsHandle;
		bool bRegistered = false;
		bool bDefeated = false;
		bool bMissing = false;
	};
	TMap<FGuid, FMember> Members;
	FString LastDiagnostic;
	bool bInitialized = false;
	bool bInitializing = false;
	bool bRegistrationComplete = false;
	bool bEndingPlay = false;
	bool bNotifying = false;
	bool bNotificationPending = false;
};
