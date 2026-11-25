// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "Abilities/AbilityPreparationTypes.h"
#include "Tasks/StateTreeAITask.h"
#include "StateTreeExecuteAbilityTask.generated.h"

class AAIController;
struct FAbilityUseExecution;
UENUM(BlueprintType)
enum class EAbilityUsePhase : uint8 { Preparing, Executing, Completed };
UENUM(BlueprintType)
enum class EAbilityUseFailure : uint8
{
	None, InvalidConfiguration, InvalidContext, NoTarget, TargetChanged, OwnerUnavailable,
	AbilityUnavailable, ActivationFailed, PreparationTimeout, ExecutionTimeout, Cancelled, NavigationUnavailable, TokenUnavailable
};

USTRUCT()
struct RPGAI_API FStateTreeExecuteAbilityInstanceData
{
	GENERATED_BODY()
	UPROPERTY(EditAnywhere, Category=Context)
	TObjectPtr<AAIController> AIController = nullptr;
	UPROPERTY(EditAnywhere, Category=Parameter, meta=(IdType="Ability"))
	FRPGId AbilityId;
	UPROPERTY(EditAnywhere, Category=Input, meta=(Optional))
	FAbilityTargetContext Target;
	UPROPERTY(EditAnywhere, Category=Output)
	TObjectPtr<AActor> ResolvedTarget = nullptr;
	UPROPERTY(EditAnywhere, Category=Output)
	EAbilityUsePhase Phase = EAbilityUsePhase::Preparing;
	UPROPERTY(EditAnywhere, Category=Output)
	EAbilityUseFailure FailureReason = EAbilityUseFailure::None;
	TSharedPtr<FAbilityUseExecution> Execution;
};

/** Requests one skill-owned preparation and one GAS activation, waiting for its actual end. */
USTRUCT(meta=(DisplayName="RPG Execute Ability", Category="RPG|AI"))
struct RPGAI_API FStateTreeExecuteAbilityTask : public FStateTreeAIActionTaskBase
{
	GENERATED_BODY()
public:
	using FInstanceDataType = FStateTreeExecuteAbilityInstanceData;
	FStateTreeExecuteAbilityTask();
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
};
