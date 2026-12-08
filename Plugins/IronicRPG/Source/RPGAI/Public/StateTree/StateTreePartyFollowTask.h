// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "PartyFollow/PartyCollaborationComponent.h"
#include "Tasks/StateTreeAITask.h"
#include "StateTreeDelegate.h"
#include "StateTreePartyFollowTask.generated.h"

class AAIController;
class UAITask_MoveTo;

USTRUCT()
struct RPGAI_API FStateTreePartyFollowInstanceData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = Context)
	TObjectPtr<AAIController> AIController = nullptr;

	/** Bind to the preceding RPG Find Follow Location task's Target output. */
	UPROPERTY(EditAnywhere, Category = Input)
	FPartyFollowTarget Target;

	/** Broadcast once when a resolved follow position is reached and the pawn is stationary. */
	UPROPERTY(EditAnywhere, Category = Output)
	FStateTreeDelegateDispatcher OnArrived;

	/** Maximum actual pawn speed considered stationary, including vertical movement. */
	UPROPERTY(EditAnywhere, Category = Parameter, meta=(ClampMin="0.0", Units="cm/s"))
	float ArrivalSpeedThreshold = 5.0f;

	UPROPERTY(EditAnywhere, Category = Parameter, meta=(ClampMin = "1.0"))
	float AcceptanceRadius = 30.0f;

	/** Keeps a short sidestep from completing before the follower has cleared the player. */
	UPROPERTY(EditAnywhere, Category = Parameter, meta=(ClampMin="1.0", Units="cm"))
	float AvoidanceAcceptanceRadius = 5.0f;

	UPROPERTY(EditAnywhere, Category = Parameter, meta=(ClampMin = "1.0"))
	float RepathDistance = 120.0f;

	UPROPERTY(EditAnywhere, Category = Parameter, meta=(ClampMin = "0.0"))
	float MinRepathInterval = 0.5f;

	/** Replan sooner near the old endpoint, while retaining a bounded request rate. */
	UPROPERTY(EditAnywhere, Category = Parameter, meta=(ClampMin="0.01", Units="s"))
	float NearGoalRepathInterval = 0.1f;

	UPROPERTY(EditAnywhere, Category = Parameter, meta=(ClampMin="1.0", Units="cm"))
	float NearGoalRepathDistance = 20.0f;

	UPROPERTY(EditAnywhere, Category = Parameter, meta=(ClampMin="0.0", Units="s"))
	float RepathLookAheadTime = 0.35f;

	/** Maximum time to keep an old move after target resolution becomes unavailable. */
	UPROPERTY(EditAnywhere, Category = Parameter, meta=(ClampMin="0.0", Units="s"))
	float NavigationGracePeriod = 0.5f;

	UPROPERTY(Transient)
	TWeakObjectPtr<AActor> TargetLeader;

	UPROPERTY(Transient)
	TObjectPtr<UAITask_MoveTo> MoveTask = nullptr;

	float TimeUntilRepath = 0.0f;
	float TimeSinceRepath = 0.0f;
	float TimeWithoutNavigation = 0.0f;
	float TimeUntilMoveRetry = 0.0f;
	uint32 TargetConfigurationRevision = 0;
	EPartyFollowTargetMode LastRequestedMode = EPartyFollowTargetMode::Hold;
	bool bWasAtFollowLocation = false;
};

/** Persistent movement action; the preceding location task owns target selection. */
USTRUCT(meta=(DisplayName = "RPG Party Follow Move", Category = "RPG|AI"))
struct RPGAI_API FStateTreePartyFollowTask : public FStateTreeAIActionTaskBase
{
	GENERATED_BODY()

	using FInstanceDataType = FStateTreePartyFollowInstanceData;

	FStateTreePartyFollowTask();
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;

private:
	static EStateTreeRunStatus UpdateMove(FInstanceDataType& Data);
	static void UpdateArrival(FStateTreeExecutionContext& Context, FInstanceDataType& Data, EStateTreeRunStatus Status);
	static void CancelMove(FInstanceDataType& Data);
};
