// Copyright Ironic Studio. All Rights Reserved.

#include "Narrative/DialogueSubsystem.h"
#include "Narrative/Dialogue.h"
#include "SaveGameSubsystem.h"
#include "Engine/GameInstance.h"
#include "UObject/StrongObjectPtr.h"

int64 UDialogueSubsystem::GetDialogueCompletionCount(FGuid DialogueId) const
{
	return DialogueId.IsValid() ? CompletionCounts.FindRef(DialogueId) : 0;
}

int64 UDialogueSubsystem::GetDialogueCompletionCountForClass(TSubclassOf<UDialogue> DialogueClass) const
{
	const UDialogue* Definition = DialogueClass ? DialogueClass->GetDefaultObject<UDialogue>() : nullptr;
	return Definition ? GetDialogueCompletionCount(Definition->DialogueId) : 0;
}

bool UDialogueSubsystem::HasCompletedDialogueForClass(TSubclassOf<UDialogue> DialogueClass) const
{
	return GetDialogueCompletionCountForClass(DialogueClass) > 0;
}

bool UDialogueSubsystem::HasCompletedDialogue(FGuid DialogueId) const
{
	return GetDialogueCompletionCount(DialogueId) > 0;
}

bool UDialogueSubsystem::IsReadyForDialogue() const
{
	if (bReplacingProgress) { return false; }
	if (const UGameInstance* Instance = GetGameInstance())
	{
		for (const USaveGameSubsystem* Save : Instance->GetSubsystemArrayCopy<USaveGameSubsystem>())
		{
			if (!Save->PendingSubsystems.IsEmpty()) { return false; }
		}
	}
	return true;
}

int64 UDialogueSubsystem::GetStartCompletionCount(FGuid DialogueId, FGuid StartId) const
{
	if (!StartId.IsValid()) { return GetDialogueCompletionCount(DialogueId); }
	const auto* Progress = PlaybackPointCounts.Find(DialogueId);
	return Progress ? Progress->Counts.FindRef(StartId) : 0;
}

bool UDialogueSubsystem::ResetStartCompletion(FGuid DialogueId, FGuid StartId)
{
	if (!StartId.IsValid()) { return ResetDialogueCompletion(DialogueId); }
	if (bReplacingProgress) { return false; }
	auto* Progress = PlaybackPointCounts.Find(DialogueId);
	if (!Progress || !Progress->Counts.Remove(StartId)) { return false; }
	if (Progress->Counts.IsEmpty()) { PlaybackPointCounts.Remove(DialogueId); }
	return true;
}

bool UDialogueSubsystem::CanReserveDialogue(FGuid DialogueId, FGuid StartId) const
{
	if (!IsReadyForDialogue() || !DialogueId.IsValid() || GetStartCompletionCount(DialogueId, StartId) > 0) { return false; }
	const auto* Starts = Reservations.Find(DialogueId);
	const auto* Owner = Starts ? Starts->Find(StartId) : nullptr;
	return !Owner || !Owner->IsValid();
}

bool UDialogueSubsystem::TryReserveDialogue(FGuid DialogueId, UObject* Requester, FGuid StartId)
{
	if (!IsValid(Requester) || !CanReserveDialogue(DialogueId, StartId)) { return false; }
	Reservations.FindOrAdd(DialogueId).Add(StartId, Requester);
	return true;
}

void UDialogueSubsystem::ReleaseDialogue(FGuid DialogueId, const UObject* Requester, FGuid StartId)
{
	auto* Starts = Reservations.Find(DialogueId);
	const auto* Owner = Starts ? Starts->Find(StartId) : nullptr;
	if (!Owner || Owner->Get() != Requester) { return; }
	Starts->Remove(StartId);
	if (Starts->IsEmpty()) { Reservations.Remove(DialogueId); }
}

void UDialogueSubsystem::RecordCompletion(FGuid DialogueId, uint64 RequestRevision, FGuid StartId)
{
	if (!bReplacingProgress && ProgressRevision == RequestRevision && DialogueId.IsValid())
	{
		int64& Count = StartId.IsValid() ?
			PlaybackPointCounts.FindOrAdd(DialogueId).Counts.FindOrAdd(StartId) : CompletionCounts.FindOrAdd(DialogueId);
		if (Count < MAX_int64) { ++Count; }
	}
}

bool UDialogueSubsystem::ResetDialogueCompletion(FGuid DialogueId)
{
	return !bReplacingProgress && CompletionCounts.Remove(DialogueId) != 0;
}

void UDialogueSubsystem::ReplaceProgress(const FDialogueProgressSaveData* Data)
{
	TGuardValue<bool> Guard(bReplacingProgress, true);
	++ProgressRevision;
	CompletionCounts = Data ? Data->CompletionCounts : TMap<FGuid, int64>();
	if (Data)
	{
		for (FGuid Id : Data->CompletedDialogues)
		{
			if (Id.IsValid() && !CompletionCounts.Contains(Id)) { CompletionCounts.Add(Id, 1); }
		}
	}
	for (auto It = CompletionCounts.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid() || It.Value() <= 0) { It.RemoveCurrent(); }
	}
	PlaybackPointCounts = Data ? Data->PlaybackPointCounts : TMap<FGuid, FDialoguePlaybackPointProgress>();
	for (auto Dialogue = PlaybackPointCounts.CreateIterator(); Dialogue; ++Dialogue)
	{
		for (auto Point = Dialogue.Value().Counts.CreateIterator(); Point; ++Point)
		{
			if (!Point.Key().IsValid() || Point.Value() <= 0) { Point.RemoveCurrent(); }
		}
		if (!Dialogue.Key().IsValid() || Dialogue.Value().Counts.IsEmpty()) { Dialogue.RemoveCurrent(); }
	}
	Reservations.Reset();
	// Cancel old requests before publishing load completion. Reentrant Begin remains blocked here.
	ProgressReplaced.Broadcast();
}

void UDialogueSubsystem::ResetAllDialogueCompletions()
{
	ReplaceProgress(nullptr);
}

FName UDialogueSubsystem::GetSaveModuleType() const
{
	return FDialogueProgressSaveData::StaticStruct()->GetFName();
}

void UDialogueSubsystem::SaveDataTo(FInstancedStruct& SaveData)
{
	FDialogueProgressSaveData Data;
	Data.CompletionCounts = CompletionCounts;
	Data.PlaybackPointCounts = PlaybackPointCounts;
	SaveData.InitializeAs<FDialogueProgressSaveData>(Data);
}

void UDialogueSubsystem::LoadDataFrom(const FInstancedStruct& SaveData)
{
	ReplaceProgress(SaveData.GetPtr<FDialogueProgressSaveData>());
	LoadCompleted.Broadcast();
}

void UDialogueSubsystem::NotifyDialogueStarted(const FDialoguePlaybackInfo& Playback)
{
	TStrongObjectPtr<UDialogueSubsystem> KeepAlive(this);
	OnDialogueStarted.Broadcast(Playback);
}

void UDialogueSubsystem::NotifyDialogueEnded(const FDialoguePlaybackInfo& Playback, ENarrativeEndReason Reason, const FString& Diagnostic)
{
	TStrongObjectPtr<UDialogueSubsystem> KeepAlive(this);
	OnDialogueEnded.Broadcast(Playback, Reason, Diagnostic);
}
