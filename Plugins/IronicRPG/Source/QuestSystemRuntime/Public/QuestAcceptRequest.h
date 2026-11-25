// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "DataTypes/RPGId.h"
#include "QuestAcceptRequest.generated.h"

class UWorld;
class UQuestInstance;
class UQuestSubsystem;
class ADialogueTrigger;
class UDialogue;
struct FStreamableHandle;

UENUM(BlueprintType)
enum class EQuestAcceptState : uint8 { Pending, Resolving, Accepted, Failed, Cancelled };

class UQuestAcceptRequest;
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FQuestAcceptResolved, UQuestAcceptRequest*, Request);
DECLARE_DELEGATE_OneParam(FQuestAcceptNativeResolved, const UQuestAcceptRequest&);

// A single asynchronous acceptance. Inspect state as well as binding OnFinished to handle an immediate rejection.
UCLASS(BlueprintType, NotBlueprintable, Transient)
class QUESTSYSTEMRUNTIME_API UQuestAcceptRequest : public UObject
{
	GENERATED_BODY()
	friend class UQuestSubsystem;
public:
	UFUNCTION(BlueprintCallable, Category="Quest")
	bool Cancel();
	UFUNCTION(BlueprintPure, Category="Quest")
	EQuestAcceptState GetState() const { return State; }
	UFUNCTION(BlueprintPure, Category="Quest")
	FRPGId GetQuestId() const { return QuestId; }
	UFUNCTION(BlueprintPure, Category="Quest")
	UQuestInstance* GetQuest() const { return Quest; }
	UFUNCTION(BlueprintPure, Category="Quest")
	FString GetDiagnostic() const { return Diagnostic; }
public:
	UPROPERTY(BlueprintAssignable, Transient, Category="Quest")
	FQuestAcceptResolved OnFinished;
private:
	UPROPERTY(Transient)
	FRPGId QuestId;
	UPROPERTY(Transient)
	TWeakObjectPtr<UObject> Context;
	UPROPERTY(Transient)
	TWeakObjectPtr<UWorld> World;
	UPROPERTY(Transient)
	TWeakObjectPtr<ADialogueTrigger> DialogueSourceTrigger;
	UPROPERTY(Transient)
	TSubclassOf<UDialogue> DialogueSourceClass;
	UPROPERTY(Transient)
	TObjectPtr<UQuestInstance> Quest;
	EQuestAcceptState State = EQuestAcceptState::Pending;
	FString Diagnostic;
	TSharedPtr<FStreamableHandle> LoadHandle;
	FQuestAcceptNativeResolved OnResolved;
};
