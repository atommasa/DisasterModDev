// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Kismet/BlueprintAsyncActionBase.h"
#include "QuestAcceptRequest.h"
#include "QuestAcceptAsyncAction.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE_ThreeParams(FQuestAcceptanceCompleted,
	UQuestInstance*, Quest, EQuestAcceptState, State, const FString&, Diagnostic);

// Blueprint execution resumes after Id-based loading and acceptance, including an immediate rejection.
UCLASS()
class QUESTSYSTEMRUNTIME_API UQuestAcceptAsyncAction : public UBlueprintAsyncActionBase
{
	GENERATED_BODY()
public:
	UFUNCTION(BlueprintCallable, Category="Quest",
		meta=(BlueprintInternalUseOnly="true", WorldContext="WorldContextObject", DefaultToSelf="ContextObject"))
	static UQuestAcceptAsyncAction* AcceptQuest(UObject* WorldContextObject, UPARAM(meta=(IdType="Quest")) FRPGId QuestId,
		UObject* ContextObject = nullptr);
	virtual void Activate() override;
private:
	UFUNCTION()
	void HandleFinished(UQuestAcceptRequest* FinishedRequest);
	void Complete(UQuestInstance* Quest, EQuestAcceptState State, const FString& Diagnostic);
public:
	UPROPERTY(BlueprintAssignable, Category="Quest")
	FQuestAcceptanceCompleted Completed;
private:
	UPROPERTY(Transient)
	TWeakObjectPtr<UObject> WorldContext;
	UPROPERTY(Transient)
	TWeakObjectPtr<UObject> Context;
	UPROPERTY(Transient)
	TObjectPtr<UQuestAcceptRequest> Request;
	FRPGId Id;
	bool bActivated = false;
	bool bCompleted = false;
};
