// Copyright Ironic Studio. All Rights Reserved.

#include "GameOverTravelSubsystem.h"
#include "SaveGameSubsystem.h"

void UGameOverTravelSubsystem::BeginRetry(USaveGameSubsystem& Save, FGuid RequestId, FGameplayTag Reason)
{
	ClearRetry(Retry.RequestId);
	Retry = {RequestId, Reason, Save.GetLoadOperationId() + 1, {}};
	ObservedSave = &Save;
	Save.OnSaveGameLoadFailed.AddUObject(this, &UGameOverTravelSubsystem::HandleLoadFailed);
}

void UGameOverTravelSubsystem::ClearRetry(FGuid RequestId)
{
	if (Retry.RequestId != RequestId) { return; }

	if (USaveGameSubsystem* Save = ObservedSave.Get()) { Save->OnSaveGameLoadFailed.RemoveAll(this); }
	ObservedSave.Reset();
	Retry = {};
}

void UGameOverTravelSubsystem::HandleLoadFailed(const FString& Diagnostic)
{
	const USaveGameSubsystem* Save = ObservedSave.Get();
	if (Retry.RequestId.IsValid() && Save && Save->GetLoadOperationId() == Retry.LoadOperationId)
	{
		Retry.Failure = FText::FromString(Diagnostic);
	}
}

void UGameOverTravelSubsystem::Deinitialize()
{
	ClearRetry(Retry.RequestId);
	Super::Deinitialize();
}
