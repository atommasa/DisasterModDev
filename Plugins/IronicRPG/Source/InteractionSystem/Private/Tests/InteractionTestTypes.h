// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "InteractionTypes.h"
#include "UObject/Object.h"
#include "InteractionTestTypes.generated.h"

class UInteractableComponent;

UCLASS()
class UInteractionTestReceiver : public UObject
{
	GENERATED_BODY()

public:
	UFUNCTION()
	void HandleRequested(AActor* Interactor, UInteractableComponent* Interactable, FGameplayTag ActionTag, FGuid RequestId);

	UFUNCTION()
	void HandleCompleted(FGuid RequestId, const FInteractionResult& Result);

	UFUNCTION()
	void HandleViewChanged(const FInteractionViewSnapshot& Snapshot);

public:
	int32 RequestCount = 0;
	int32 CompletionCount = 0;
	FGuid LastRequestId;
	FGameplayTag LastActionTag;
	FInteractionResult LastResult;
	TWeakObjectPtr<UInteractableComponent> LastInteractable;
	TWeakObjectPtr<AActor> RemoveConditionTagWhenPending;
};

UCLASS()
class UInteractionTestCondition : public URPGCondition
{
	GENERATED_BODY()

public:
	virtual bool ExecuteCondition_Implementation() const override;
};
