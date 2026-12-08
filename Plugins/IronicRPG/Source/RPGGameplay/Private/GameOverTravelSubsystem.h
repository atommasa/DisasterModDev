// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "GameplayTagContainer.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "GameOverTravelSubsystem.generated.h"

class USaveGameSubsystem;

struct FGameOverRetry
{
	FGuid RequestId;
	FGameplayTag Reason;
	uint32 LoadOperationId = 0;
	TOptional<FText> Failure;
};

/** Carries the pending retry across gameplay worlds while the save providers restore the session. */
UCLASS()
class UGameOverTravelSubsystem : public UGameInstanceSubsystem
{
	GENERATED_BODY()

public:
	void BeginRetry(USaveGameSubsystem& Save, FGuid RequestId, FGameplayTag Reason);
	void ClearRetry(FGuid RequestId);
	const FGameOverRetry& GetRetry() const { return Retry; }
	virtual void Deinitialize() override;

private:
	void HandleLoadFailed(const FString& Diagnostic);

private:
	TWeakObjectPtr<USaveGameSubsystem> ObservedSave;
	FGameOverRetry Retry;
};
