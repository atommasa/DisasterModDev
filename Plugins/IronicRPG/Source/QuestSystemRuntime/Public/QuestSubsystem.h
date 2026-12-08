// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "QuestRuntimeTypes.h"
#include "QuestAcceptRequest.h"
#include "Engine/EngineBaseTypes.h"
#include "Narrative/DialogueQuestAcceptor.h"
#include "Quests/QuestJournal.h"
#include "QuestSubsystem.generated.h"

class UQuest;

// GameInstance-wide shared quest registry. No Blueprint subclass is required.
UCLASS(BlueprintType, NotBlueprintable)
class QUESTSYSTEMRUNTIME_API UQuestSubsystem : public UGameInstanceSubsystem, public IDialogueQuestAcceptor, public IQuestJournalProvider
{
	GENERATED_BODY()
	friend class UQuestInstance;
#if WITH_DEV_AUTOMATION_TESTS
	friend struct FQuestSubsystemTestAccess;
#endif
public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual TArray<FQuestJournalEntry> ReadQuestJournal() const override;
	virtual FSimpleMulticastDelegate& OnQuestJournalChanged() override { return QuestJournalChanged; }
	// Load the registered Quest Blueprint class by stable q0000-style Id, then accept it. Successful loads resolve on a later tick.
	UFUNCTION(BlueprintCallable, Category="Quest", meta=(DefaultToSelf="ContextObject"))
	UQuestAcceptRequest* RequestAcceptQuest(UPARAM(meta=(IdType="Quest")) FRPGId QuestId, UObject* ContextObject = nullptr);
	UFUNCTION(BlueprintCallable, Category="Quest")
	bool CancelQuestAcceptance(UQuestAcceptRequest* Request);
	// Cancel the pending request or active run identified by this stable Id.
	UFUNCTION(BlueprintCallable, Category="Quest")
	bool CancelQuest(UPARAM(meta=(IdType="Quest")) FRPGId QuestId);
	UFUNCTION(BlueprintPure, Category="Quest")
	UQuestInstance* GetActiveQuest(UPARAM(meta=(IdType="Quest")) FRPGId QuestId) const;
	UFUNCTION(BlueprintPure, Category="Quest")
	bool HasActiveQuest(UPARAM(meta=(IdType="Quest")) FRPGId QuestId) const;
	UFUNCTION(BlueprintPure, Category="Quest")
	bool HasPendingQuest(UPARAM(meta=(IdType="Quest")) FRPGId QuestId) const;
	// Active takes precedence over session history. Pending acceptance is queried separately.
	UFUNCTION(BlueprintPure, Category="Quest")
	EQuestStatus GetLatestQuestStatus(UPARAM(meta=(IdType="Quest")) FRPGId QuestId) const;
	// An empty Id returns all session results; a malformed nonempty Id returns none. No class references are retained.
	UFUNCTION(BlueprintPure, Category="Quest")
	TArray<FQuestHistoryEntry> GetQuestHistory(UPARAM(meta=(IdType="Quest")) FRPGId QuestId = FRPGId()) const;
	// Count successful End results only. Failure and cancellation never increment this session-only count.
	UFUNCTION(BlueprintPure, Category="Quest")
	int64 GetQuestCompletionCount(UPARAM(meta=(IdType="Quest")) FRPGId QuestId) const;
	UFUNCTION(BlueprintCallable, Category="Quest")
	int32 CancelAllQuests();
	UFUNCTION(BlueprintPure, Category="Quest")
	TArray<UQuestInstance*> GetActiveQuests() const;
	static bool IsValidQuestId(FRPGId QuestId);
	// Explains the most recent acceptance rejection; accepted runtime failures are available on the returned instance.
	UFUNCTION(BlueprintPure, Category="Quest")
	FString GetLastDiagnostic() const { return LastDiagnostic; }
private:
	virtual FSimpleDelegate RequestDialogueQuest(FRPGId QuestId, APlayerController* Player, FDialogueQuestAcceptance Completion) override;
	virtual FSimpleDelegate RequestDialogueQuestFromSource(
		FRPGId QuestId, APlayerController* Player, AActor* SourceActor, FDialogueQuestAcceptance Completion) override;
	UQuestInstance* AcceptLoadedQuestClass(TSubclassOf<UQuest> QuestClass, UObject* ContextObject, UQuestAcceptRequest* Request = nullptr);
	bool CancelQuestInstance(UQuestInstance* Quest);
	void ResolveAcceptance(UQuestAcceptRequest* Request, FSoftObjectPath ClassPath);
	void FinishAcceptance(UQuestAcceptRequest* Request, EQuestAcceptState State, const FString& Diagnostic, UQuestInstance* Quest = nullptr);
	void CommitFinished(UQuestInstance* Quest);
	int32 CancelAll(EQuestEndReason Reason);
	void HandleWorldCleanup(UWorld* World, bool bSessionEnded, bool bCleanupResources);
	void HandleWorldTick(UWorld* World, ELevelTick TickType, float DeltaSeconds);
public:
	// Registered before any graph execution. Bind this event before requesting acceptance to observe immediate graph completion.
	UPROPERTY(BlueprintAssignable, Transient, Category="Quest")
	FQuestAccepted OnQuestAccepted;
	// All current goals exist and are subscribed, but their batch activation has not started yet.
	UPROPERTY(BlueprintAssignable, Transient, Category="Quest")
	FQuestGroupChanged OnQuestGroupChanged;
	UPROPERTY(BlueprintAssignable, Transient, Category="Quest")
	FQuestObjectiveChanged OnQuestObjectiveChanged;
	// History is committed and the Id slot is released before this event. Reaccepting here is allowed.
	UPROPERTY(BlueprintAssignable, Transient, Category="Quest")
	FQuestEnded OnQuestEnded;
private:
	UPROPERTY(Transient)
	TArray<TObjectPtr<UQuestAcceptRequest>> PendingRequests;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UQuestInstance>> ActiveInstances;
	UPROPERTY(Transient)
	TArray<FQuestHistoryEntry> History;
	FSimpleMulticastDelegate QuestJournalChanged;
	TSet<FName> PreparingIds;
	FString LastDiagnostic;
	bool bShuttingDown = false;
	bool bCancellingAll = false;
	FDelegateHandle WorldCleanupHandle;
	FDelegateHandle WorldTickHandle;
};
