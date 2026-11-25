// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "StateTreeTaskBase.h"
#include "StateTreePlayAnimationTask.generated.h"

struct FCharacterAnimMontageRequest;

USTRUCT()
struct RPGAI_API FStateTreePlayAnimationTaskInstanceData
{
	GENERATED_BODY()

	// Bind the character receiving the request, usually the schema Actor context.
	UPROPERTY(EditAnywhere, Category = Input)
	TObjectPtr<AActor> Actor = nullptr;

	UPROPERTY(EditAnywhere, Category = Parameter, meta=(DisplayName="AnimMontage Tag"))
	FGameplayTag AnimationTag;

	TSharedPtr<const FCharacterAnimMontageRequest> Request;
	TWeakObjectPtr<AActor> RequestActor;
};

/** Waits for chooser-driven montage loading. Success means playback started, not completed. */
USTRUCT(meta=(DisplayName="RPG Play AnimMontage By Tag", Category="RPG|AnimMontage"))
struct RPGAI_API FStateTreePlayAnimationTask : public FStateTreeTaskCommonBase
{
	GENERATED_BODY()

public:
	using FInstanceDataType = FStateTreePlayAnimationTaskInstanceData;
	FStateTreePlayAnimationTask();
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
};
