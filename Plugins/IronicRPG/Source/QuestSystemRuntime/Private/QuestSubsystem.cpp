// Copyright Ironic Studio. All Rights Reserved.
#include "QuestSubsystem.h"
#include "QuestInstance.h"
#include "Quest.h"
#include "DialogueTrigger.h"
#include "Engine/GameInstance.h"
#include "GameFramework/PlayerController.h"
#include "Engine/World.h"
#include "UObject/StrongObjectPtr.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "TimerManager.h"
#include "Misc/ScopeExit.h"

DEFINE_LOG_CATEGORY_STATIC(LogQuestRewards, Log, All);

void UQuestSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	bShuttingDown = false;
	WorldCleanupHandle = FWorldDelegates::OnWorldCleanup.AddUObject(this, &UQuestSubsystem::HandleWorldCleanup);
	WorldTickHandle = FWorldDelegates::OnWorldTickStart.AddUObject(this, &UQuestSubsystem::HandleWorldTick);
}

void UQuestSubsystem::Deinitialize()
{
	bShuttingDown = true;
	FWorldDelegates::OnWorldCleanup.Remove(WorldCleanupHandle);
	FWorldDelegates::OnWorldTickStart.Remove(WorldTickHandle);
	CancelAll(EQuestEndReason::Shutdown);
	QuestJournalChanged.Clear();
	OnQuestAccepted.Clear(); OnQuestGroupChanged.Clear(); OnQuestObjectiveChanged.Clear(); OnQuestEnded.Clear();
	Super::Deinitialize();
}

UQuestInstance* UQuestSubsystem::AcceptLoadedQuestClass(TSubclassOf<UQuest> QuestClass, UObject* ContextObject, UQuestAcceptRequest* Request)
{
	TStrongObjectPtr<UQuestSubsystem> KeepAlive(this);
	LastDiagnostic.Reset();
	if (bShuttingDown || bCancellingAll)
	{ LastDiagnostic = TEXT("Quest service is shutting down or cancelling its current scope."); return nullptr; }
	const FRPGId Id = QuestClass ? QuestClass->GetDefaultObject<UQuest>()->GetId() : FRPGId();
	if (PreparingIds.Contains(Id.Id) || (HasPendingQuest(Id) && !Request))
	{ LastDiagnostic = TEXT("This Quest already has a pending acceptance."); return nullptr; }
	for (const UQuestInstance* Quest : ActiveInstances)
	{
		if (Quest->QuestClass == QuestClass || (QuestClass && Quest->GetQuestId().IsValid() &&
			Quest->GetQuestId() == QuestClass->GetDefaultObject<UQuest>()->GetId()))
		{ LastDiagnostic = TEXT("This Quest class already has an active or finishing instance."); return nullptr; }
	}
	TStrongObjectPtr<UQuestInstance> Quest(NewObject<UQuestInstance>(this));
	PreparingIds.Add(Id.Id);
	ON_SCOPE_EXIT { PreparingIds.Remove(Id.Id); };
	if (!Quest->Prepare(this, QuestClass, ContextObject ? ContextObject : GetGameInstance()))
	{ LastDiagnostic = Quest->GetLastDiagnostic(); return nullptr; }
	if (bShuttingDown || bCancellingAll || (Request && Request->State != EQuestAcceptState::Resolving))
	{ LastDiagnostic = TEXT("Quest acceptance was cancelled while evaluating prerequisites."); return nullptr; }
	if (Request) { PendingRequests.RemoveSingle(Request); }
	if (Request)
	{
		Quest->DialogueSourceTrigger = Request->DialogueSourceTrigger;
		Quest->DialogueSourceClass = Request->DialogueSourceClass;
	}
	PreparingIds.Remove(Id.Id);
	ActiveInstances.Add(Quest.Get());
	OnQuestAccepted.Broadcast(Quest.Get());
	Quest->Start();
	if (Quest->GetQuestStatus() == EQuestStatus::Active) { QuestJournalChanged.Broadcast(); }
	return Quest.Get();
}

bool UQuestSubsystem::CancelQuestInstance(UQuestInstance* Quest)
{
	if (!IsValid(Quest) || !ActiveInstances.Contains(Quest)) { return false; }
	return Quest->RequestFinish(EQuestStatus::Cancelled, EQuestEndReason::CancelledByCaller);
}

int32 UQuestSubsystem::CancelAllQuests() { return CancelAll(EQuestEndReason::CancelledByCaller); }

int32 UQuestSubsystem::CancelAll(EQuestEndReason Reason)
{
	TStrongObjectPtr<UQuestSubsystem> KeepAlive(this);
	TGuardValue<bool> Guard(bCancellingAll, true);
	int32 Count = 0;
	TArray<TStrongObjectPtr<UQuestAcceptRequest>> Requests;
	for (UQuestAcceptRequest* Item : PendingRequests) { Requests.Emplace(Item); }
	for (const auto& Request : Requests) { Count += CancelQuestAcceptance(Request.Get()) ? 1 : 0; }
	TArray<TStrongObjectPtr<UQuestInstance>> Snapshot;
	for (UQuestInstance* Quest : ActiveInstances) { Snapshot.Emplace(Quest); }
	for (auto& Quest : Snapshot) { Count += Quest->RequestFinish(EQuestStatus::Cancelled, Reason) ? 1 : 0; }
	return Count;
}

TArray<UQuestInstance*> UQuestSubsystem::GetActiveQuests() const
{
	TArray<UQuestInstance*> Result;
	for (UQuestInstance* Quest : ActiveInstances) { if (Quest->GetQuestStatus() == EQuestStatus::Active) { Result.Add(Quest); } }
	return Result;
}

void UQuestSubsystem::CommitFinished(UQuestInstance* Quest)
{
	if (!ActiveInstances.Contains(Quest)) { return; }
	if (Quest->GetQuestStatus() == EQuestStatus::Succeeded && !Quest->RetireEncountersOnSuccess.IsEmpty())
	{
		UWorld* World = Quest->ExecutionWorld.Get();
		auto* Encounters = IEnemyEncounterProvider::Find(World);
		for (const FEnemyEncounterKey& Key : Quest->RetireEncountersOnSuccess)
		{
			if (!Encounters || !Encounters->ClearEnemyEncounter(*World, Key, true))
			{
				UE_LOG(LogTemp, Warning, TEXT("Quest %s could not retire Enemy Encounter %s in %s."), *Quest->GetQuestId().ToString(),
					*Key.EncounterId.ToString(), *Key.ZoneId.ToString());
			}
		}
	}
	if (Quest->GetQuestStatus() == EQuestStatus::Succeeded && !Quest->CompletionRewards.IsEmpty())
	{
		IGameplayRewardReceiver* Receiver = nullptr;
		if (UGameInstance* Game = GetGameInstance())
		{
			Game->ForEachSubsystem<UGameInstanceSubsystem>([&Receiver](UGameInstanceSubsystem* Subsystem)
			{
				if (!Receiver) { Receiver = Cast<IGameplayRewardReceiver>(Subsystem); }
			});
		}

		FQuestRewardResult& RewardResult = Quest->RewardResult;
		if (!Receiver) { RewardResult.Diagnostic = TEXT("The gameplay reward receiver is unavailable."); }
		const bool bGranted = Receiver && Receiver->GrantRewards(Quest->CompletionRewards, RewardResult.Diagnostic);
		RewardResult.State = bGranted ? EQuestRewardState::Granted : EQuestRewardState::Failed;
		if (!bGranted)
		{
			UE_LOG(LogQuestRewards, Warning, TEXT("Quest %s could not grant its completion rewards: %s"),
				*Quest->GetQuestId().ToString(), *RewardResult.Diagnostic);
		}
	}

	if (ActiveInstances.RemoveSingle(Quest) == 0) { return; }
	auto& Entry = History.AddDefaulted_GetRef();
	Entry.QuestId = Quest->GetQuestId(); Entry.InstanceId = Quest->GetInstanceId();
	Entry.DisplayName = Quest->GetDisplayName();
	Entry.Status = Quest->GetQuestStatus(); Entry.Reason = Quest->GetEndReason(); Entry.LastNodeId = Quest->GetCurrentNodeId();
	Entry.Objectives = Quest->GetObjectiveViews();
	Entry.RewardResult = Quest->RewardResult;
	Entry.Category.Tag = Quest->Category;
	Entry.Description = Quest->Description;
	QuestJournalChanged.Broadcast();
}

void UQuestSubsystem::HandleWorldCleanup(UWorld* World, bool, bool)
{
	TGuardValue<bool> Guard(bCancellingAll, true);
	TArray<TStrongObjectPtr<UQuestAcceptRequest>> Requests;
	for (UQuestAcceptRequest* Item : PendingRequests) { Requests.Emplace(Item); }
	for (const auto& Request : Requests)
	{ if (Request->World.Get() == World) { CancelQuestAcceptance(Request.Get()); } }
	TArray<TStrongObjectPtr<UQuestInstance>> Snapshot;
	for (UQuestInstance* Quest : ActiveInstances) { if (Quest->ExecutionWorld.Get() == World) { Snapshot.Emplace(Quest); } }
	for (auto& Quest : Snapshot) { Quest->RequestFinish(EQuestStatus::Cancelled, EQuestEndReason::WorldEnded); }
}

void UQuestSubsystem::HandleWorldTick(UWorld* World, ELevelTick, float)
{
	TArray<TStrongObjectPtr<UQuestAcceptRequest>> Requests;
	for (UQuestAcceptRequest* Item : PendingRequests) { Requests.Emplace(Item); }
	for (const auto& StrongRequest : Requests)
	{
		UQuestAcceptRequest* Request = StrongRequest.Get();
		if (Request->World.Get() == World && (!Request->Context.IsValid() || Request->Context->GetWorld() != World))
		{ CancelQuestAcceptance(Request); }
	}
	TArray<TStrongObjectPtr<UQuestInstance>> Snapshot;
	for (UQuestInstance* Quest : ActiveInstances) { if (Quest->ExecutionWorld.Get() == World) { Snapshot.Emplace(Quest); } }
	for (auto& Quest : Snapshot)
	{ if (!Quest->IsContextValid()) { Quest->RequestFinish(EQuestStatus::Cancelled, EQuestEndReason::ContextLost); } }
}

bool UQuestSubsystem::IsValidQuestId(FRPGId QuestId)
{
	const FString Value = QuestId.ToString();
	if (Value.Len() != 5 || Value[0] != TEXT('q')) { return false; }
	for (int32 Index = 1; Index < 5; ++Index) { if (Value[Index] < TEXT('0') || Value[Index] > TEXT('9')) { return false; } }
	return true;
}

UQuestAcceptRequest* UQuestSubsystem::RequestAcceptQuest(FRPGId QuestId, UObject* ContextObject)
{
	TStrongObjectPtr<UQuestAcceptRequest> Request(NewObject<UQuestAcceptRequest>(this));
	Request->QuestId = QuestId;
	Request->Context = ContextObject ? ContextObject : GetGameInstance();
	UWorld* World = Request->Context.IsValid() ? Request->Context->GetWorld() : nullptr;
	Request->World = World;
	auto Reject = [&](const TCHAR* Message)
	{ FinishAcceptance(Request.Get(), EQuestAcceptState::Failed, Message); return Request.Get(); };
	if (bShuttingDown || bCancellingAll) { return Reject(TEXT("Quest scope is closing.")); }
	if (!IsValidQuestId(QuestId)) { return Reject(TEXT("Quest Id must use q followed by exactly four digits.")); }
	if (!World || !World->IsGameWorld() || World->bIsTearingDown || World->IsBeingCleanedUp() || World->GetGameInstance() != GetGameInstance())
	{ return Reject(TEXT("Quest context must belong to this GameInstance's live game world.")); }
	if (HasPendingQuest(QuestId) || GetActiveQuest(QuestId)) { return Reject(TEXT("This Quest is already loading or active.")); }
	const FSoftObjectPath Path = UAssetManager::Get().GetPrimaryAssetPath(FPrimaryAssetId(TEXT("Quest"), QuestId.Id));
	if (Path.IsNull()) { return Reject(TEXT("Quest Id is not registered. Claim and save its Quest Blueprint first.")); }
	PendingRequests.Add(Request.Get());
	TWeakObjectPtr<UQuestSubsystem> Service(this);
	TWeakObjectPtr<UQuestAcceptRequest> WeakRequest(Request.Get());
	Request->LoadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(Path,
		FStreamableDelegate::CreateLambda([Service, WeakRequest, Path]()
		{
			if (!Service.IsValid() || !WeakRequest.IsValid() || WeakRequest->State != EQuestAcceptState::Pending) { return; }
			UWorld* Target = WeakRequest->World.Get();
			if (!Target) { Service->CancelQuestAcceptance(WeakRequest.Get()); return; }
			Target->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(Service.Get(), [Service, WeakRequest, Path]()
			{ if (Service.IsValid() && WeakRequest.IsValid()) { Service->ResolveAcceptance(WeakRequest.Get(), Path); } }));
		}));
	if (!Request->LoadHandle.IsValid()) { return Reject(TEXT("Quest class load could not be requested.")); }
	return Request.Get();
}

FSimpleDelegate UQuestSubsystem::RequestDialogueQuest(FRPGId QuestId, APlayerController* Player, FDialogueQuestAcceptance Completion)
{
	return RequestDialogueQuestFromSource(QuestId, Player, nullptr, MoveTemp(Completion));
}

FSimpleDelegate UQuestSubsystem::RequestDialogueQuestFromSource(
	FRPGId QuestId, APlayerController* Player, AActor* SourceActor, FDialogueQuestAcceptance Completion)
{
	UQuestAcceptRequest* Request = RequestAcceptQuest(QuestId, Player);
	if (auto* Trigger = Cast<ADialogueTrigger>(SourceActor); IsValid(Trigger) && IsValid(Player) &&
		!Trigger->IsActorBeingDestroyed() && Trigger->GetWorld() == Player->GetWorld() && Request->GetState() == EQuestAcceptState::Pending)
	{
		Request->DialogueSourceTrigger = Trigger;
		Request->DialogueSourceClass = Trigger->DialogueClass;
	}
	if (Request->GetState() != EQuestAcceptState::Pending)
	{
		Completion.ExecuteIfBound(Request->GetState() == EQuestAcceptState::Accepted, Request->GetDiagnostic());
		return {};
	}
	Request->OnResolved.BindLambda([Completion = MoveTemp(Completion)](const UQuestAcceptRequest& Finished)
	{
		Completion.ExecuteIfBound(Finished.GetState() == EQuestAcceptState::Accepted, Finished.GetDiagnostic());
	});
	return FSimpleDelegate::CreateWeakLambda(Request, [Request]() { Request->Cancel(); });
}

void UQuestSubsystem::ResolveAcceptance(UQuestAcceptRequest* Request, FSoftObjectPath ClassPath)
{
	if (!PendingRequests.Contains(Request) || Request->State != EQuestAcceptState::Pending) { return; }
	TStrongObjectPtr<UQuestSubsystem> ServiceAlive(this);
	TStrongObjectPtr<UQuestAcceptRequest> KeepAlive(Request);
	if (bShuttingDown || !Request->Context.IsValid() || !Request->World.IsValid() ||
		Request->Context->GetWorld() != Request->World.Get() || Request->World->bIsTearingDown || Request->World->IsBeingCleanedUp())
	{ CancelQuestAcceptance(Request); return; }
	auto* Class = Cast<UClass>(ClassPath.ResolveObject());
	if (!Class || !Class->IsChildOf(UQuest::StaticClass()) || Class->GetDefaultObject<UQuest>()->GetId() != Request->QuestId)
	{ FinishAcceptance(Request, EQuestAcceptState::Failed, TEXT("Loaded class does not match the requested Quest Id.")); return; }
	Request->State = EQuestAcceptState::Resolving;
	UQuestInstance* Quest = AcceptLoadedQuestClass(Class, Request->Context.Get(), Request);
	FinishAcceptance(Request, Quest ? EQuestAcceptState::Accepted : EQuestAcceptState::Failed, Quest ? FString() : LastDiagnostic, Quest);
}

void UQuestSubsystem::FinishAcceptance(UQuestAcceptRequest* Request, EQuestAcceptState State, const FString& Diagnostic, UQuestInstance* Quest)
{
	if (Request->State != EQuestAcceptState::Pending && Request->State != EQuestAcceptState::Resolving) { return; }
	TStrongObjectPtr<UQuestAcceptRequest> KeepAlive(Request);
	PendingRequests.RemoveSingle(Request);
	Request->State = State; Request->Diagnostic = Diagnostic; Request->Quest = Quest;
	Request->DialogueSourceTrigger.Reset();
	Request->DialogueSourceClass = nullptr;
	if (Request->LoadHandle.IsValid())
	{
		if (State == EQuestAcceptState::Cancelled) { Request->LoadHandle->CancelHandle(); }
		Request->LoadHandle.Reset();
	}
	Request->OnFinished.Broadcast(Request);
	Request->OnFinished.Clear();
	FQuestAcceptNativeResolved Completion = MoveTemp(Request->OnResolved);
	Completion.ExecuteIfBound(*Request);
}

bool UQuestSubsystem::CancelQuestAcceptance(UQuestAcceptRequest* Request)
{
	if (!IsValid(Request) || !PendingRequests.Contains(Request) ||
		(Request->State != EQuestAcceptState::Pending && Request->State != EQuestAcceptState::Resolving)) { return false; }
	FinishAcceptance(Request, EQuestAcceptState::Cancelled, TEXT("Quest acceptance cancelled."));
	return true;
}

bool UQuestSubsystem::HasPendingQuest(FRPGId QuestId) const
{
	return IsValidQuestId(QuestId) && (PreparingIds.Contains(QuestId.Id) ||
		PendingRequests.ContainsByPredicate([QuestId](const auto& Item) { return Item->QuestId == QuestId; }));
}

UQuestInstance* UQuestSubsystem::GetActiveQuest(FRPGId QuestId) const
{
	if (!IsValidQuestId(QuestId)) { return nullptr; }
	for (UQuestInstance* Quest : ActiveInstances)
	{ if (Quest->GetQuestId() == QuestId && Quest->GetQuestStatus() == EQuestStatus::Active) { return Quest; } }
	return nullptr;
}

bool UQuestSubsystem::HasActiveQuest(FRPGId QuestId) const { return GetActiveQuest(QuestId) != nullptr; }

bool UQuestSubsystem::CancelQuest(FRPGId QuestId)
{
	for (UQuestAcceptRequest* Request : PendingRequests) { if (Request->QuestId == QuestId) { return CancelQuestAcceptance(Request); } }
	return CancelQuestInstance(GetActiveQuest(QuestId));
}

EQuestStatus UQuestSubsystem::GetLatestQuestStatus(FRPGId QuestId) const
{
	if (!IsValidQuestId(QuestId)) { return EQuestStatus::Inactive; }
	if (GetActiveQuest(QuestId)) { return EQuestStatus::Active; }
	for (int32 Index = History.Num() - 1; Index >= 0; --Index)
	{ if (History[Index].QuestId == QuestId) { return History[Index].Status; } }
	return EQuestStatus::Inactive;
}

TArray<FQuestHistoryEntry> UQuestSubsystem::GetQuestHistory(FRPGId QuestId) const
{
	TArray<FQuestHistoryEntry> Result;
	if (!QuestId.IsValid()) { return History; }
	if (!IsValidQuestId(QuestId)) { return Result; }
	for (const auto& Entry : History) { if (Entry.QuestId == QuestId) { Result.Add(Entry); } }
	return Result;
}

int64 UQuestSubsystem::GetQuestCompletionCount(FRPGId QuestId) const
{
	int64 Count = 0;
	if (!IsValidQuestId(QuestId)) { return Count; }
	for (const auto& Entry : History) { if (Entry.QuestId == QuestId && Entry.Status == EQuestStatus::Succeeded) { ++Count; } }
	return Count;
}
