// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Abilities/AbilityPreparationTypes.h"
#include "Characters/Components/CombatComponent.h"
#include "DataTypes/RPGId.h"
#include "StateTreeConditionBase.h"
#include "Tasks/StateTreeAITask.h"
#include "StateTreeMeleeAttackTask.generated.h"

class AAIController;
class ACharacter;
class URPGAbilitySystemComponent;
class UAITask_MoveTo;
struct FMeleeAbilityExecution;

UENUM(BlueprintType)
enum class EMeleeAttackPhase : uint8 { Approach, Execute };

UENUM(BlueprintType)
enum class EMeleeAttackFailure : uint8
{
	None, InvalidConfiguration, InvalidContext, NoTarget, TargetChanged, OwnerUnavailable,
	AbilityUnavailable, ActivationFailed, ApproachTimeout, ExecutionTimeout, Cancelled, NavigationUnavailable, TokenUnavailable
};

USTRUCT()
struct RPGAI_API FStateTreeMeleeAttackInstanceData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = Context)
	TObjectPtr<AAIController> AIController = nullptr;

	/** Bind the currently visible engagement target, not the player pawn unconditionally. */
	UPROPERTY(EditAnywhere, Category = Input)
	TObjectPtr<AActor> TargetActor = nullptr;

	/** Optional preference from the preceding positioning action; ownership is acquired again. */
	UPROPERTY(EditAnywhere, Category = Input, meta=(Optional))
	int32 PreferredSlotIndex = INDEX_NONE;

	UPROPERTY(EditAnywhere, Category = Parameter, meta=(IdType="Ability"))
	FRPGId AbilityId;

	/** Horizontal actor-center range; this does not alter the ability's damage trace range. */
	UPROPERTY(EditAnywhere, Category = Parameter, meta=(ClampMin="1.0", Units="cm"))
	float AttackRange = 220.0f;

	UPROPERTY(EditAnywhere, Category = Parameter, meta=(ClampMin="1.0", Units="cm/s"))
	float ApproachSpeed = 450.0f;

	UPROPERTY(EditAnywhere, Category = Parameter, meta=(ClampMin="0.1", Units="s"))
	float ApproachTimeout = 6.0f;

	/** Safety limit for an ability that never ends, not an animation-based success timer. */
	UPROPERTY(EditAnywhere, Category = Parameter, meta=(ClampMin="0.1", Units="s"))
	float ExecutionTimeout = 10.0f;

	UPROPERTY(EditAnywhere, Category = Parameter, meta=(ClampMin="0.05", Units="s"))
	float MoveUpdateInterval = 0.15f;

	UPROPERTY(EditAnywhere, Category = Parameter, meta=(ClampMin="0.0", ClampMax="90.0", Units="deg"))
	float FacingTolerance = 15.0f;

	UPROPERTY(EditAnywhere, Category = Parameter, meta=(ClampMin="0.0", Units="cm"))
	float SlotPadding = 20.0f;

	UPROPERTY(EditAnywhere, Category = Output)
	EMeleeAttackPhase Phase = EMeleeAttackPhase::Approach;

	UPROPERTY(EditAnywhere, Category = Output)
	EMeleeAttackFailure FailureReason = EMeleeAttackFailure::None;

	UPROPERTY(EditAnywhere, Category = Output)
	int32 SlotIndex = INDEX_NONE;

	UPROPERTY(EditAnywhere, Category = Output)
	FVector Destination = FVector::ZeroVector;

	UPROPERTY(Transient)
	TObjectPtr<UAITask_MoveTo> MoveTask = nullptr;

	TWeakObjectPtr<ACharacter> BoundCharacter;
	TWeakObjectPtr<AAIController> BoundController;
	TWeakObjectPtr<AActor> BoundTarget;
	TWeakObjectPtr<URPGAbilitySystemComponent> BoundASC;
	TSharedPtr<FMeleeAbilityExecution> Execution;
	TWeakObjectPtr<UCombatComponent> BoundCombat;
	FAttackTokenHandle AttackToken;
	FGuid ContactHandle;
	TWeakObjectPtr<AActor> PreviousFocus;
	FVector PreviousFocalPoint = FVector::ZeroVector;
	FRPGId BoundAbilityId;
	float PreviousSpeed = 0.0f;
	float EffectiveAttackRange = 0.0f;
	float Elapsed = 0.0f;
	float MoveTimeRemaining = 0.0f;
	bool bPreviousOrientToMovement = false;
	bool bPreviousControllerRotation = false;
	bool bConfigured = false;
	// Internal compatibility state; new actions source these settings exclusively from their skill.
	bool bSkillDriven = false;
	bool bImmediate = false;
	FAbilityTargetContext RequestedTarget;
};

/** One approach and one GAS activation. A normal ability end succeeds; interruption or invalidation fails. */
USTRUCT(meta=(DisplayName="RPG Melee Attack", Category="RPG|AI"))
struct RPGAI_API FStateTreeMeleeAttackTask : public FStateTreeAIActionTaskBase
{
	GENERATED_BODY()
public:
	using FInstanceDataType = FStateTreeMeleeAttackInstanceData;
	FStateTreeMeleeAttackTask();
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;

};

USTRUCT()
struct RPGAI_API FStateTreeMeleeAbilityReadyInstanceData
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, Category = Context)
	TObjectPtr<AAIController> AIController = nullptr;

	UPROPERTY(EditAnywhere, Category = Parameter, meta=(IdType="Ability"))
	FRPGId AbilityId;

	// Optional explicit action target; otherwise use the controller engagement target.
	UPROPERTY(EditAnywhere, Category = Input, meta=(Optional))
	TObjectPtr<AActor> TargetActor = nullptr;
};

/** Checks GAS and attack-token availability without activating or reserving anything. */
USTRUCT(meta=(DisplayName="RPG Can Use Melee Ability", Category="RPG|AI"))
struct RPGAI_API FStateTreeMeleeAbilityReadyCondition : public FStateTreeConditionCommonBase
{
	GENERATED_BODY()
public:
	using FInstanceDataType = FStateTreeMeleeAbilityReadyInstanceData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;
};

/** A token-only preview for custom attack decisions. It never allocates a reservation. */
USTRUCT(meta=(DisplayName="RPG Can Acquire Attack Token", Category="RPG|AI"))
struct RPGAI_API FStateTreeAttackTokenAvailableCondition : public FStateTreeConditionCommonBase
{
	GENERATED_BODY()
public:
	using FInstanceDataType = FStateTreeMeleeAbilityReadyInstanceData;
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual bool TestCondition(FStateTreeExecutionContext& Context) const override;
};
