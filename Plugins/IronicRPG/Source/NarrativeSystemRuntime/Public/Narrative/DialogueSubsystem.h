// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Subsystems/GameInstanceSubsystem.h"
#include "SaveGame/Saveable.h"
#include "Narrative/NarrativePlaybackTypes.h"
#include "DialogueSubsystem.generated.h"

USTRUCT()
struct NARRATIVESYSTEMRUNTIME_API FDialoguePlaybackPointProgress
{
	GENERATED_BODY()

	UPROPERTY(SaveGame)
	TMap<FGuid, int64> Counts;
};

USTRUCT()
struct NARRATIVESYSTEMRUNTIME_API FDialogueProgressSaveData
{
	GENERATED_BODY()

public:
	UPROPERTY(SaveGame)
	TMap<FGuid, int64> CompletionCounts;

	// Legacy default-start completions from saves written before counts.
	UPROPERTY(SaveGame)
	TSet<FGuid> CompletedDialogues;

	// Serialized name retained for compatibility. Keys now identify named Starts.
	UPROPERTY(SaveGame)
	TMap<FGuid, FDialoguePlaybackPointProgress> PlaybackPointCounts;
};

class UDialogue;

// Shared dialogue services and completion history for this GameInstance/save slot.
UCLASS(BlueprintType, NotBlueprintable)
class NARRATIVESYSTEMRUNTIME_API UDialogueSubsystem : public UGameInstanceSubsystem, public ISaveable
{
	GENERATED_BODY()
	friend class UNarrativeSystemComponent;

public:
	// Number of normal completions; canceled/failed requests do not count.
	UFUNCTION(BlueprintPure, Category="Narrative|Dialogue")
	int64 GetDialogueCompletionCount(FGuid DialogueId) const;

	// An invalid StartId selects Default Start.
	UFUNCTION(BlueprintPure, Category="Narrative|Dialogue")
	int64 GetStartCompletionCount(FGuid DialogueId, FGuid StartId) const;

	UFUNCTION(BlueprintCallable, Category="Narrative|Dialogue")
	bool ResetStartCompletion(FGuid DialogueId, FGuid StartId);

	// Uses the selected Dialogue class identity. Null or missing identity returns zero.
	UFUNCTION(BlueprintPure, Category="Narrative|Dialogue")
	int64 GetDialogueCompletionCountForClass(TSubclassOf<UDialogue> DialogueClass) const;

	UFUNCTION(BlueprintPure, Category="Narrative|Dialogue")
	bool HasCompletedDialogueForClass(TSubclassOf<UDialogue> DialogueClass) const;

	UFUNCTION(BlueprintPure, Category="Narrative|Dialogue")
	bool HasCompletedDialogue(FGuid DialogueId) const;

	UFUNCTION(BlueprintCallable, Category="Narrative|Dialogue")
	bool ResetDialogueCompletion(FGuid DialogueId);

	// Also cancels accepted requests from the previous progress context.
	UFUNCTION(BlueprintCallable, Category="Narrative|Dialogue")
	void ResetAllDialogueCompletions();

	bool IsReadyForDialogue() const;
	bool CanReserveDialogue(FGuid DialogueId, FGuid StartId) const;
	bool TryReserveDialogue(FGuid DialogueId, UObject* Requester, FGuid StartId = FGuid());
	void ReleaseDialogue(FGuid DialogueId, const UObject* Requester, FGuid StartId = FGuid());
	void RecordCompletion(FGuid DialogueId, uint64 RequestRevision, FGuid StartId = FGuid());
	uint64 GetProgressRevision() const { return ProgressRevision; }
	FSimpleMulticastDelegate& OnProgressReplaced() { return ProgressReplaced; }

public: // ISaveable
	virtual FName GetSaveModuleType() const override;
	virtual void SaveDataTo(FInstancedStruct& SaveData) override;
	virtual void LoadDataFrom(const FInstancedStruct& SaveData) override;
	virtual FSimpleMulticastDelegate& OnLoadComplete() override { return LoadCompleted; }

public:
	// Accepted and initialized, before actor placement, input changes or the first graph node. Rejected starts emit nothing.
	UPROPERTY(BlueprintAssignable, Category="Narrative|Dialogue")
	FDialoguePlaybackStarted OnDialogueStarted;

	// Emitted once after cleanup and completion history are committed. Playback identifies the finished request.
	UPROPERTY(BlueprintAssignable, Category="Narrative|Dialogue")
	FDialoguePlaybackEnded OnDialogueEnded;

private:
	void NotifyDialogueStarted(const FDialoguePlaybackInfo& Playback);
	void NotifyDialogueEnded(const FDialoguePlaybackInfo& Playback, ENarrativeEndReason Reason, const FString& Diagnostic);
	void ReplaceProgress(const FDialogueProgressSaveData* Data);

private:
	UPROPERTY(Transient)
	TMap<FGuid, int64> CompletionCounts;

	UPROPERTY(Transient)
	TMap<FGuid, FDialoguePlaybackPointProgress> PlaybackPointCounts;

	TMap<FGuid, TMap<FGuid, TWeakObjectPtr<UObject>>> Reservations;
	FSimpleMulticastDelegate ProgressReplaced;
	FSimpleMulticastDelegate LoadCompleted;
	uint64 ProgressRevision = 0;
	bool bReplacingProgress = false;
};
