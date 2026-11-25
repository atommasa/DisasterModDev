// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "PartyFollow/PartyCollaborationComponent.h"
#include "Tasks/StateTreeAITask.h"
#include "StateTreeFindFollowLocationTask.generated.h"

class AAIController;

USTRUCT()
struct RPGAI_API FStateTreeFindFollowLocationInstanceData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = Context)
	TObjectPtr<AAIController> AIController = nullptr;

	UPROPERTY(EditAnywhere, Category = Parameter, meta=(ClampMin = "0.01"))
	float UpdateInterval = 0.1f;

	/** Caps the sample interval while the leader moves or navigation is unavailable. */
	UPROPERTY(EditAnywhere, Category = Parameter, meta=(ClampMin="0.01", Units="s"))
	float MovingUpdateInterval = 0.1f;

	UPROPERTY(EditAnywhere, Category = Output)
	FPartyFollowTarget Target;

	UPROPERTY(Transient)
	TObjectPtr<UPartyCollaborationComponent> FollowComponent = nullptr;

	float TimeUntilUpdate = 0.0f;
};

/** Publishes one follow target for the movement task without issuing navigation requests. */
USTRUCT(meta=(DisplayName = "RPG Find Follow Location", Category = "RPG|AI"))
struct RPGAI_API FStateTreeFindFollowLocationTask : public FStateTreeAITaskBase
{
	GENERATED_BODY()

	using FInstanceDataType = FStateTreeFindFollowLocationInstanceData;

	FStateTreeFindFollowLocationTask();
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;

private:
	static EStateTreeRunStatus UpdateTarget(FInstanceDataType& Data);
};
