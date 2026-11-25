// Copyright Ironic Studio. All Rights Reserved.
#include "QuestAcceptAsyncAction.h"
#include "QuestSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "UObject/StrongObjectPtr.h"

UQuestAcceptAsyncAction* UQuestAcceptAsyncAction::AcceptQuest(UObject* WorldContextObject, FRPGId QuestId, UObject* ContextObject)
{
	auto* Action = NewObject<UQuestAcceptAsyncAction>();
	Action->WorldContext = WorldContextObject;
	Action->Context = ContextObject;
	Action->Id = QuestId;
	UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContextObject, EGetWorldErrorMode::ReturnNull) : nullptr;
	if (World && World->GetGameInstance()) { Action->RegisterWithGameInstance(World->GetGameInstance()); }
	return Action;
}

void UQuestAcceptAsyncAction::Activate()
{
	if (bActivated) { return; }
	bActivated = true;
	TStrongObjectPtr<UQuestAcceptAsyncAction> KeepAlive(this);
	UWorld* World = GEngine ? GEngine->GetWorldFromContextObject(WorldContext.Get(), EGetWorldErrorMode::ReturnNull) : nullptr;
	auto* Game = World ? World->GetGameInstance() : nullptr;
	auto* Service = Game ? Game->GetSubsystem<UQuestSubsystem>() : nullptr;
	if (!Service || Context.IsStale())
	{ Complete(nullptr, EQuestAcceptState::Failed, TEXT("Quest acceptance requires a live GameInstance and context.")); return; }
	Request = Service->RequestAcceptQuest(Id, Context.Get());
	if (Request->GetState() == EQuestAcceptState::Pending)
	{ Request->OnFinished.AddDynamic(this, &UQuestAcceptAsyncAction::HandleFinished); }
	else { HandleFinished(Request); }
}

void UQuestAcceptAsyncAction::HandleFinished(UQuestAcceptRequest* FinishedRequest)
{
	if (FinishedRequest != Request) { return; }
	Complete(FinishedRequest->GetQuest(), FinishedRequest->GetState(), FinishedRequest->GetDiagnostic());
}

void UQuestAcceptAsyncAction::Complete(UQuestInstance* Quest, EQuestAcceptState State, const FString& Diagnostic)
{
	if (bCompleted) { return; }
	bCompleted = true;
	TStrongObjectPtr<UQuestAcceptAsyncAction> KeepAlive(this);
	if (Request) { Request->OnFinished.RemoveDynamic(this, &UQuestAcceptAsyncAction::HandleFinished); }
	Completed.Broadcast(Quest, State, Diagnostic);
	Completed.Clear();
	Request = nullptr;
	SetReadyToDestroy();
}
