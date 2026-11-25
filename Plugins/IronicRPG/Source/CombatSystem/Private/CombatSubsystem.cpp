// Copyright Ironic Studio. All Rights Reserved.
#include "CombatSubsystem.h"
#include "Characters/CombatSignalSubsystem.h"
#include "Characters/CombatActorValidation.h"
#include "Characters/Components/CombatComponent.h"
#include "AbilitySystemComponent.h"
#include "Misc/RPGTeamAgentInterface.h"
#include "Engine/World.h"
#include "GameFramework/Pawn.h"
#include "TimerManager.h"
#include "CharacterSubsystem.h"
#include "Engine/GameInstance.h"
#include "GameFramework/PlayerController.h"

struct FCombatGroupState
{
	struct FRelationship
	{
		TWeakObjectPtr<AActor> A;
		TWeakObjectPtr<AActor> B;
		bool bHostile = false;
	};
	struct FGroup
	{
		FGuid Id;
		TArray<TWeakObjectPtr<AActor>> Members;
	};
	struct FSubscription
	{
		TWeakObjectPtr<UAbilitySystemComponent> ASC;
		TWeakObjectPtr<UCombatComponent> Combat;
		FDelegateHandle Tags;
		FDelegateHandle Availability;
		FDelegateHandle ExitRequested;
		void Unbind()
		{
			if (UAbilitySystemComponent* Component = ASC.Get()) { Component->RegisterGenericGameplayTagEvent().Remove(Tags); }
			if (UCombatComponent* Component = Combat.Get())
			{
				Component->OnCombatAvailabilityChanged.Remove(Availability);
				Component->OnCombatExitRequested.Remove(ExitRequested);
			}
		}
	};
	struct FTarget
	{
		TWeakObjectPtr<AActor> Target;
		ECombatTargetMode Mode = ECombatTargetMode::Uncontrolled;
		double Expiry = -1.0;
		bool bPinned = false;
	};
	TArray<FRelationship> Relationships;
	TArray<FGroup> Groups;
	TMap<TWeakObjectPtr<AActor>, FSubscription> Subscriptions;
	TMap<TWeakObjectPtr<AActor>, FTarget> Targets;
};

bool UCombatSubsystem::DoesSupportWorldType(EWorldType::Type WorldType) const
{
	return WorldType == EWorldType::Game || WorldType == EWorldType::PIE || WorldType == EWorldType::GamePreview;
}

void UCombatSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);
	Collection.InitializeDependency<UCombatSignalSubsystem>();
	State = MakeShared<FCombatGroupState>();
	SignalSubscription = GetWorld()->GetSubsystem<UCombatSignalSubsystem>()->OnSignal.AddWeakLambda(this,
		[this](ECombatSignalKind Kind, AActor* Source, AActor* Target)
		{
			// EngagementStarted is an output of committed registration, not another registration request.
			if (Kind == ECombatSignalKind::EngagementStarted) { return; }
			if (Target) { RegisterEngagement(Source, Target); }
			if (Target && GetCombatTargetMode(Source) == ECombatTargetMode::Player) { SetPlayerCombatTarget(Source, Target, false); }
		});
	UCombatSignalSubsystem* Signals = GetWorld()->GetSubsystem<UCombatSignalSubsystem>();
	AITargetSubscription = Signals->OnAICombatTargetChanged.AddUObject(this, &ThisClass::HandleAITargetChanged);
	if (!Signals->CombatTargetProvider.IsBound()) { Signals->CombatTargetProvider.BindUObject(this, &ThisClass::GetCombatTarget); }
	if (!Signals->CombatTargetPinnedProvider.IsBound()) { Signals->CombatTargetPinnedProvider.BindUObject(this, &ThisClass::IsCombatTargetPinned); }
	if (!Signals->CombatOpponentsProvider.IsBound()) { Signals->CombatOpponentsProvider.BindUObject(this, &ThisClass::GetCombatOpponents); }
	if (!Signals->CombatParticipationProvider.IsBound())
	{
		Signals->CombatParticipationProvider.BindUObject(this, &ThisClass::QueryCombatParticipation);
		Signals->NotifyCombatContextChanged();
	}
}

void UCombatSubsystem::Deinitialize()
{
	GetWorld()->GetTimerManager().ClearTimer(TargetExpiryTimer);
	if (UCombatSignalSubsystem* Signals = GetWorld()->GetSubsystem<UCombatSignalSubsystem>())
	{
		Signals->OnSignal.Remove(SignalSubscription);
		Signals->OnAICombatTargetChanged.Remove(AITargetSubscription);
		if (Signals->CombatTargetProvider.IsBoundToObject(this)) { Signals->CombatTargetProvider.Unbind(); }
		if (Signals->CombatTargetPinnedProvider.IsBoundToObject(this)) { Signals->CombatTargetPinnedProvider.Unbind(); }
		if (Signals->CombatOpponentsProvider.IsBoundToObject(this)) { Signals->CombatOpponentsProvider.Unbind(); }
		if (Signals->CombatParticipationProvider.IsBoundToObject(this))
		{
			Signals->CombatParticipationProvider.Unbind();
			Signals->NotifyCombatContextChanged();
		}
	}
	if (State)
	{
		for (auto& Pair : State->Subscriptions)
		{
			Pair.Value.Unbind();
			if (AActor* Actor = Pair.Key.Get())
			{
				Actor->OnEndPlay.RemoveDynamic(this, &ThisClass::HandleParticipantEndPlay);
				if (APawn* Pawn = Cast<APawn>(Actor)) { Pawn->ReceiveControllerChangedDelegate.RemoveDynamic(this, &ThisClass::HandleControllerChanged); }
			}
		}
	}
	State.Reset();
	OnCombatGroupsChanged.Clear();
	OnCombatTargetsChanged.Clear();
	Super::Deinitialize();
}

bool UCombatSubsystem::CanParticipate(const AActor* Actor) const
{
	if (!State || GetWorld()->GetNetMode() == NM_Client || !UE::IronicRPG::Combat::IsActorAvailable(Actor)
		|| !Actor->HasAuthority() || Actor->GetWorld() != GetWorld()) { return false; }
	const UCombatComponent* Combat = Actor->FindComponentByClass<UCombatComponent>();
	return Combat && Combat->IsRegistered() && Cast<IRPGTeamAgentInterface>(Actor);
}

bool UCombatSubsystem::RegisterEngagement(AActor* Initiator, AActor* Opponent)
{
	return AddRelationship(Initiator, Opponent, true);
}

bool UCombatSubsystem::JoinCombatWith(AActor* Supporter, AActor* Participant)
{
	if (!GetCombatGroupId(Participant).IsValid()) { return false; }
	return AddRelationship(Supporter, Participant, false);
}

bool UCombatSubsystem::AddRelationship(AActor* A, AActor* B, bool bHostile)
{
	if (A == B || !CanParticipate(A) || !CanParticipate(B)) { return false; }
	const IRPGTeamAgentInterface* Team = Cast<IRPGTeamAgentInterface>(A);
	const ETeamAttitude::Type Required = bHostile ? ETeamAttitude::Hostile : ETeamAttitude::Friendly;
	if (Team->GetTeamAttitudeTowards(static_cast<const AActor*>(B)) != Required) { return false; }
	for (const auto& Link : State->Relationships)
	{
		if ((Link.A == A && Link.B == B) || (Link.A == B && Link.B == A)) { return Link.bHostile == bHostile; }
	}
	State->Relationships.Add({ A, B, bHostile });
	RebuildGroups();
	PublishCombatGroupsChanged();
	if (bHostile && GetCombatOpponents(A).Contains(B))
	{
		GetWorld()->GetSubsystem<UCombatSignalSubsystem>()->Report(ECombatSignalKind::EngagementStarted, A, B);
	}
	return true;
}

bool UCombatSubsystem::RemoveParticipant(AActor* Participant)
{
	if (!State || !Participant || Participant->GetWorld() != GetWorld() || GetWorld()->GetNetMode() == NM_Client) { return false; }
	const int32 Removed = State->Relationships.RemoveAll([Participant](const auto& Link) { return Link.A == Participant || Link.B == Participant; });
	int32 RemovedTargets = 0;
	for (auto It = State->Targets.CreateIterator(); It; ++It)
	{
		if (It.Key() == Participant || It.Value().Target == Participant) { It.RemoveCurrent(); ++RemovedTargets; }
	}
	if (!Removed && !RemovedTargets) { return false; }
	RebuildGroups();
	RefreshTargetTimer();
	if (Removed) { PublishCombatGroupsChanged(); }
	if (RemovedTargets) { OnCombatTargetsChanged.Broadcast(); }
	return true;
}

void UCombatSubsystem::RebuildGroups()
{
	State->Relationships.RemoveAll([this](const auto& Link) { return !CanParticipate(Link.A.Get()) || !CanParticipate(Link.B.Get()); });
	TArray<FCombatGroupState::FGroup> Previous = MoveTemp(State->Groups);
	TArray<TWeakObjectPtr<AActor>> Remaining;
	for (const auto& Link : State->Relationships) { Remaining.AddUnique(Link.A); Remaining.AddUnique(Link.B); }
	TSet<FGuid> UsedIds;
	while (!Remaining.IsEmpty())
	{
		FCombatGroupState::FGroup Group;
		Group.Members.Add(Remaining[0]);
		Remaining.RemoveAt(0);
		bool bHasHostility = false;
		for (int32 Index = 0; Index < Group.Members.Num(); ++Index)
		{
			for (const auto& Link : State->Relationships)
			{
				if (Link.A != Group.Members[Index] && Link.B != Group.Members[Index]) { continue; }
				bHasHostility |= Link.bHostile;
				const TWeakObjectPtr<AActor> Other = Link.A == Group.Members[Index] ? Link.B : Link.A;
				if (Remaining.Remove(Other)) { Group.Members.Add(Other); }
			}
		}
		if (!bHasHostility) { continue; }
		for (const auto& Old : Previous)
		{
			if (UsedIds.Contains(Old.Id)) { continue; }
			if (Old.Members.ContainsByPredicate([&Group](const auto& Actor) { return Group.Members.Contains(Actor); }))
			{
				Group.Id = Old.Id;
				break;
			}
		}
		if (!Group.Id.IsValid()) { Group.Id = FGuid::NewGuid(); }
		UsedIds.Add(Group.Id);
		State->Groups.Add(MoveTemp(Group));
	}
	// Friendly support links cannot keep an encounter alive after its last hostile relationship disappears.
	State->Relationships.RemoveAll([this](const auto& Link) { return !GetCombatGroupId(Link.A.Get()).IsValid(); });
	SyncSubscriptions();
}

void UCombatSubsystem::SyncSubscriptions()
{
	TArray<TWeakObjectPtr<AActor>> Members;
	for (const auto& Group : State->Groups) { for (const auto& Actor : Group.Members) { Members.AddUnique(Actor); } }
	for (const auto& Pair : State->Targets) { Members.AddUnique(Pair.Key); Members.AddUnique(Pair.Value.Target); }
	for (auto It = State->Subscriptions.CreateIterator(); It; ++It)
	{
		if (Members.Contains(It.Key())) { continue; }
		It.Value().Unbind();
		if (AActor* Actor = It.Key().Get())
		{
			Actor->OnEndPlay.RemoveDynamic(this, &ThisClass::HandleParticipantEndPlay);
			if (APawn* Pawn = Cast<APawn>(Actor)) { Pawn->ReceiveControllerChangedDelegate.RemoveDynamic(this, &ThisClass::HandleControllerChanged); }
		}
		It.RemoveCurrent();
	}
	for (const auto& Member : Members)
	{
		if (State->Subscriptions.Contains(Member)) { continue; }
		AActor* Actor = Member.Get();
		if (!Actor) { continue; }
		Actor->OnEndPlay.AddUniqueDynamic(this, &ThisClass::HandleParticipantEndPlay);
		if (APawn* Pawn = Cast<APawn>(Actor)) { Pawn->ReceiveControllerChangedDelegate.AddUniqueDynamic(this, &ThisClass::HandleControllerChanged); }
		FCombatGroupState::FSubscription Subscription;
		Subscription.ASC = Actor->FindComponentByClass<UAbilitySystemComponent>();
		Subscription.Combat = Actor->FindComponentByClass<UCombatComponent>();
		if (UAbilitySystemComponent* ASC = Subscription.ASC.Get())
		{
			Subscription.Tags = ASC->RegisterGenericGameplayTagEvent().AddWeakLambda(this,
				[this](FGameplayTag, int32) { HandleAvailabilityChanged(); });
		}
		Subscription.Availability = Subscription.Combat->OnCombatAvailabilityChanged.AddUObject(this, &ThisClass::HandleAvailabilityChanged);
		Subscription.ExitRequested = Subscription.Combat->OnCombatExitRequested.AddWeakLambda(this,
			[this, Member]() { if (AActor* Participant = Member.Get()) { RemoveParticipant(Participant); } });
		State->Subscriptions.Add(Member, Subscription);
	}
}

void UCombatSubsystem::HandleAvailabilityChanged()
{
	if (!State) { return; }
	const bool bInvalidGroups = State->Relationships.ContainsByPredicate([this](const auto& Link)
		{ return !CanParticipate(Link.A.Get()) || !CanParticipate(Link.B.Get()); });
	HandleTargetExpiry();
	if (bInvalidGroups) { RebuildGroups(); PublishCombatGroupsChanged(); }
}

void UCombatSubsystem::HandleParticipantEndPlay(AActor* Actor, EEndPlayReason::Type Reason) { RemoveParticipant(Actor); }

FGuid UCombatSubsystem::GetCombatGroupId(AActor* Participant) const
{
	if (!CanParticipate(Participant)) { return FGuid(); }
	for (const auto& Group : State->Groups) { if (Group.Members.Contains(Participant)) { return Group.Id; } }
	return FGuid();
}

TArray<AActor*> UCombatSubsystem::GetGroupParticipants(FGuid GroupId) const
{
	TArray<AActor*> Result;
	if (!State || !GroupId.IsValid()) { return Result; }
	for (const auto& Group : State->Groups)
	{
		if (Group.Id != GroupId) { continue; }
		for (const auto& Member : Group.Members) { if (CanParticipate(Member.Get())) { Result.Add(Member.Get()); } }
		break;
	}
	return Result;
}

TArray<AActor*> UCombatSubsystem::GetCombatOpponents(AActor* Participant) const
{
	TArray<AActor*> Result;
	if (!CanParticipate(Participant)) { return Result; }
	const IRPGTeamAgentInterface* Team = Cast<IRPGTeamAgentInterface>(Participant);
	for (AActor* Actor : GetGroupParticipants(GetCombatGroupId(Participant)))
	{
		if (Actor != Participant && Team->GetTeamAttitudeTowards(static_cast<const AActor*>(Actor)) == ETeamAttitude::Hostile) { Result.Add(Actor); }
	}
	return Result;
}

TArray<AActor*> UCombatSubsystem::GetCombatTeamMembers(AActor* Participant, bool bIncludeSelf) const
{
	TArray<AActor*> Result;
	if (!CanParticipate(Participant)) { return Result; }
	const FGameplayTag TeamTag = Cast<IRPGTeamAgentInterface>(Participant)->GetTeamTag();
	if (!TeamTag.IsValid()) { return Result; }
	for (AActor* Actor : GetGroupParticipants(GetCombatGroupId(Participant)))
	{
		if (!bIncludeSelf && Actor == Participant) { continue; }
		const IRPGTeamAgentInterface* Team = Cast<IRPGTeamAgentInterface>(Actor);
		if (Team && Team->GetTeamTag() == TeamTag) { Result.Add(Actor); }
	}
	return Result;
}
void UCombatSubsystem::PublishCombatGroupsChanged()
{
	OnCombatGroupsChanged.Broadcast();
	if (UCombatSignalSubsystem* Signals = GetWorld()->GetSubsystem<UCombatSignalSubsystem>()) { Signals->NotifyCombatContextChanged(); }
}

FCombatParticipationInfo UCombatSubsystem::QueryCombatParticipation(AActor* Character) const
{
	FCombatParticipationInfo Info;
	Info.bReady = State.IsValid() && GetWorld()->GetNetMode() != NM_Client && IsValid(Character) && Character->GetWorld() == GetWorld();
	if (!Info.bReady) { return Info; }
	Info.bInCombatGroup = GetCombatGroupId(Character).IsValid();
	UGameInstance* Game = GetWorld()->GetGameInstance();
	if (!Game) { return Info; }
	for (UCharacterSubsystem* Party : Game->GetSubsystemArrayCopy<UCharacterSubsystem>())
	{
		const TArray<ABaseCharacter*> Members = Party->GetPartyMemberInstances();
		if (!Members.Contains(Character)) { continue; }
		for (ABaseCharacter* Member : Members) { Info.bPartyInCombat |= GetCombatGroupId(Member).IsValid(); }
	}
	return Info;
}

bool UCombatSubsystem::IsPlayerInCombat(APlayerController* PlayerController, bool bIncludeParty) const
{
	if (!IsValid(PlayerController) || PlayerController->IsActorBeingDestroyed()
		|| PlayerController->GetWorld() != GetWorld()) { return false; }
	APawn* ControlledPawn = PlayerController->GetPawn();
	if (!IsValid(ControlledPawn) || ControlledPawn->IsActorBeingDestroyed()) { return false; }
	if (GetCombatGroupId(ControlledPawn).IsValid()) { return true; }
	if (!bIncludeParty) { return false; }

	UGameInstance* Game = GetWorld() ? GetWorld()->GetGameInstance() : nullptr;
	if (!Game) { return false; }
	for (UCharacterSubsystem* Party : Game->GetSubsystemArrayCopy<UCharacterSubsystem>())
	{
		const TArray<ABaseCharacter*> Members = Party->GetPartyMemberInstances();
		if (!Members.Contains(ControlledPawn)) { continue; }
		for (ABaseCharacter* Member : Members)
		{
			if (GetCombatGroupId(Member).IsValid()) { return true; }
		}
	}
	return false;
}

ECombatTargetMode UCombatSubsystem::GetCombatTargetMode(AActor* Character) const
{
	const APawn* Pawn = Cast<APawn>(Character);
	if (!CanParticipate(Pawn) || !Pawn->GetController()) { return ECombatTargetMode::Uncontrolled; }
	return Pawn->IsPlayerControlled() ? ECombatTargetMode::Player : ECombatTargetMode::AI;
}

AActor* UCombatSubsystem::GetCombatTarget(AActor* Character) const
{
	if (!CanParticipate(Character)) { return nullptr; }
	const FCombatGroupState::FTarget* Record = State->Targets.Find(Character);
	if (!Record || (Record->Expiry >= 0.0 && GetWorld()->GetTimeSeconds() >= Record->Expiry) || !CanParticipate(Record->Target.Get()))
	{
		return nullptr;
	}
	const IRPGTeamAgentInterface* Team = Cast<IRPGTeamAgentInterface>(Character);
	return Team->GetTeamAttitudeTowards(static_cast<const AActor*>(Record->Target.Get())) == ETeamAttitude::Hostile ? Record->Target.Get() : nullptr;
}

bool UCombatSubsystem::SetPlayerCombatTarget(AActor* Character, AActor* Target, bool bPinTarget)
{
	if (GetCombatTargetMode(Character) != ECombatTargetMode::Player) { return false; }
	if (!Target) { return SetCombatTarget(Character, nullptr, bPinTarget); }
	if (!bPinTarget)
	{
		const auto* Current = State->Targets.Find(Character);
		if (Current && Current->bPinned && GetCombatTarget(Character)) { return true; }
		if (!FMath::IsFinite(PlayerTargetHoldTime) || PlayerTargetHoldTime <= 0.0f) { return false; }
	}
	return SetCombatTarget(Character, Target, bPinTarget);
}

bool UCombatSubsystem::IsCombatTargetPinned(AActor* Character) const
{
	const auto* Record = State ? State->Targets.Find(Character) : nullptr;
	return Record && Record->bPinned && GetCombatTarget(Character) != nullptr;
}

bool UCombatSubsystem::SetCombatTarget(AActor* Character, AActor* Target, bool bPinned)
{
	if (!CanParticipate(Character)) { return false; }
	if (!Target) { ClearCombatTarget(Character); return true; }
	const IRPGTeamAgentInterface* Team = Cast<IRPGTeamAgentInterface>(Character);
	if (Target == Character || !CanParticipate(Target) || Team->GetTeamAttitudeTowards(static_cast<const AActor*>(Target)) != ETeamAttitude::Hostile)
	{
		return false;
	}
	FCombatGroupState::FTarget Record;
	Record.Target = Target;
	Record.Mode = GetCombatTargetMode(Character);
	Record.bPinned = bPinned;
	if (Record.Mode == ECombatTargetMode::Player && !bPinned) { Record.Expiry = GetWorld()->GetTimeSeconds() + PlayerTargetHoldTime; }
	const auto* Previous = State->Targets.Find(Character);
	const bool bChanged = GetCombatTarget(Character) != Target || !Previous || Previous->Mode != Record.Mode || Previous->bPinned != bPinned;
	State->Targets.Add(Character, Record);
	SyncSubscriptions();
	RefreshTargetTimer();
	if (bChanged) { OnCombatTargetsChanged.Broadcast(); }
	return true;
}

bool UCombatSubsystem::ClearCombatTarget(AActor* Character)
{
	if (!State || !IsValid(Character) || !Character->HasAuthority() || Character->GetWorld() != GetWorld()) { return false; }
	if (!State->Targets.Remove(Character)) { return false; }
	SyncSubscriptions();
	RefreshTargetTimer();
	OnCombatTargetsChanged.Broadcast();
	return true;
}

void UCombatSubsystem::HandleAITargetChanged(AActor* Character, AActor* Target)
{
	if (GetCombatTargetMode(Character) != ECombatTargetMode::AI || !SetCombatTarget(Character, Target, false)) { return; }
	const UCombatComponent* Combat = Character->FindComponentByClass<UCombatComponent>();
	// Selection alone is not combat. Explicit entry republishes the controller's selected target.
	if (Target && Combat && Combat->IsInCombat()) { RegisterEngagement(Character, Target); }
}

void UCombatSubsystem::HandleControllerChanged(APawn* Pawn, AController* OldController, AController* NewController)
{
	if (!State) { return; }
	auto* Record = State->Targets.Find(Pawn);
	if (!Record) { return; }
	AActor* Target = GetCombatTarget(Pawn);
	if (!Target) { ClearCombatTarget(Pawn); return; }
	Record->Mode = GetCombatTargetMode(Pawn);
	// A bounded unpossessed gap still reserves the target during synchronous party control handoff.
	Record->bPinned = false;
	const float Hold = FMath::IsFinite(PlayerTargetHoldTime) ? FMath::Max(0.0f, PlayerTargetHoldTime) : 0.0f;
	const float Duration = Record->Mode == ECombatTargetMode::Uncontrolled ? FMath::Max(0.05f, Hold) : Hold;
	Record->Expiry = Record->Mode == ECombatTargetMode::AI ? -1.0 : GetWorld()->GetTimeSeconds() + Duration;
	RefreshTargetTimer();
	OnCombatTargetsChanged.Broadcast();
}

void UCombatSubsystem::RefreshTargetTimer()
{
	GetWorld()->GetTimerManager().ClearTimer(TargetExpiryTimer);
	if (!State) { return; }
	double Next = TNumericLimits<double>::Max();
	for (const auto& Pair : State->Targets) { if (Pair.Value.Expiry >= 0.0) { Next = FMath::Min(Next, Pair.Value.Expiry); } }
	if (Next == TNumericLimits<double>::Max()) { return; }
	const float Delay = FMath::Max(0.001f, static_cast<float>(Next - GetWorld()->GetTimeSeconds()));
	GetWorld()->GetTimerManager().SetTimer(TargetExpiryTimer, this, &ThisClass::HandleTargetExpiry, Delay, false);
}

void UCombatSubsystem::HandleTargetExpiry()
{
	if (!State) { return; }
	bool bChanged = false;
	for (auto It = State->Targets.CreateIterator(); It; ++It)
	{
		if (!GetCombatTarget(It.Key().Get())) { It.RemoveCurrent(); bChanged = true; }
	}
	if (bChanged) { SyncSubscriptions(); }
	RefreshTargetTimer();
	if (bChanged) { OnCombatTargetsChanged.Broadcast(); }
}

TArray<AActor*> UCombatSubsystem::GetTargetingActors(AActor* Target) const
{
	TArray<AActor*> Result;
	if (!CanParticipate(Target)) { return Result; }
	for (const auto& Pair : State->Targets)
	{
		AActor* Actor = Pair.Key.Get();
		if (GetCombatTarget(Actor) == Target) { Result.Add(Actor); }
	}
	return Result;
}

int32 UCombatSubsystem::CountTargetingActors(AActor* Target, const TArray<AActor*>& Characters) const
{
	if (!CanParticipate(Target)) { return 0; }
	TSet<AActor*> Counted;
	for (AActor* Actor : Characters)
	{
		if (GetCombatTarget(Actor) == Target) { Counted.Add(Actor); }
	}
	return Counted.Num();
}
