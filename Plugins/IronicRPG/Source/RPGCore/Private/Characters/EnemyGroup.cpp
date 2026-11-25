// Copyright Ironic Studio. All Rights Reserved.
#include "Characters/EnemyGroup.h"
#include "Characters/BaseCharacter.h"
#include "Characters/Components/CombatComponent.h"
#include "AbilitySystemComponent.h"
#include "Components/SceneComponent.h"
#include "Engine/World.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/Package.h"

AEnemyGroup::AEnemyGroup()
{
	PrimaryActorTick.bCanEverTick = false;
	SetRootComponent(CreateDefaultSubobject<USceneComponent>(TEXT("Root")));
}

void AEnemyGroup::BeginPlay()
{
	Super::BeginPlay();
	InitializeRoster();
}

AEnemyGroup* AEnemyGroup::ResolveReference(const TSoftObjectPtr<AEnemyGroup>& Reference, const UWorld* World)
{
	if (!IsValid(World) || Reference.IsNull()) { return nullptr; }
	FSoftObjectPath Path = Reference.ToSoftObjectPath();
#if WITH_EDITOR
	if (World->WorldType == EWorldType::PIE)
	{
		const int32 Instance = World->GetOutermost()->GetPIEInstanceID();
		if (Instance == INDEX_NONE) { return nullptr; }
		Path.FixupForPIE(Instance);
	}
#endif
	auto* Group = Cast<AEnemyGroup>(Path.ResolveObject());
	return IsValid(Group) && !Group->IsActorBeingDestroyed() && Group->GetWorld() == World ? Group : nullptr;
}

void AEnemyGroup::InitializeRoster()
{
	if (bInitialized || bEndingPlay || !GetWorld() || !GetWorld()->IsGameWorld()) { return; }
	bInitialized = bInitializing = true;
	for (const auto& Reference : PlacedEnemies)
	{
		if (Reference.IsNull()) { continue; }
		AActor* Enemy = Reference.Get();
		bool bSeen = false;
		for (const auto& Pair : Members) { bSeen |= Enemy && Pair.Value.Enemy.Get() == Enemy; }
		if (bSeen) { continue; }
		const FGuid Ticket = FGuid::NewGuid();
		Members.Add(Ticket);
		if (!RegisterEnemy(Enemy, Ticket).IsValid()) { Members.FindChecked(Ticket).bMissing = true; }
	}
	bRegistrationComplete = !bAllowFutureEnemies;
	bInitializing = false;
}

FGuid AEnemyGroup::ReserveEnemy()
{
	InitializeRoster();
	LastDiagnostic.Reset();
	if (!HasAuthority() || !bInitialized || bRegistrationComplete || bEndingPlay)
	{
		LastDiagnostic = TEXT("Enemy Group registration is closed. Enable Allow Future Enemies and reserve before completing registration.");
		return {};
	}
	const FGuid Ticket = FGuid::NewGuid();
	Members.Add(Ticket);
	NotifyChanged();
	return Ticket;
}

FGuid AEnemyGroup::RegisterEnemy(AActor* Enemy, FGuid Reservation)
{
	InitializeRoster();
	LastDiagnostic.Reset();
	UCombatComponent* Combat = IsValid(Enemy) ? Enemy->FindComponentByClass<UCombatComponent>() : nullptr;
	UAbilitySystemComponent* ASC = IsValid(Enemy) ? Enemy->FindComponentByClass<UAbilitySystemComponent>() : nullptr;
	if (!HasAuthority() || !bInitialized || bEndingPlay || !Combat || !ASC || Enemy->IsActorBeingDestroyed() || Enemy->GetWorld() != GetWorld())
	{
		LastDiagnostic = TEXT("An enemy must be a live, same-world Actor with Combat and Ability System components.");
		return {};
	}
	FGuid InstanceId;
	if (auto* Character = Cast<ABaseCharacter>(Enemy))
	{
		InstanceId = Character->GetInstanceId();
		if (!InstanceId.IsValid()) { LastDiagnostic = TEXT("Finish spawning the character before registering it with an Enemy Group."); return {}; }
	}
	for (const auto& Pair : Members)
	{
		if (Pair.Value.Enemy.Get() == Enemy || (InstanceId.IsValid() && Pair.Value.InstanceId == InstanceId))
		{
			if ((!Reservation.IsValid() || Reservation == Pair.Key) && Pair.Value.Enemy.Get() == Enemy) { return Pair.Key; }
			LastDiagnostic = TEXT("One enemy instance cannot fill multiple reservations.");
			return {};
		}
	}
	if (!Reservation.IsValid())
	{
		if (bRegistrationComplete) { LastDiagnostic = TEXT("New enemies require a reservation after registration is complete."); return {}; }
		Reservation = FGuid::NewGuid();
		Members.Add(Reservation);
	}
	FMember* Member = Members.Find(Reservation);
	if (!Member || Member->bRegistered || Member->bMissing)
	{
		LastDiagnostic = TEXT("Enemy reservation is unknown, already filled, or failed.");
		return {};
	}
	Member->Enemy = Enemy;
	Member->Combat = Combat;
	Member->AbilitySystem = ASC;
	Member->InstanceId = InstanceId;
	Member->bRegistered = true;
	Member->bDefeated = Combat->IsCharacterDead();
	Member->AvailabilityHandle = Combat->OnCombatAvailabilityChanged.AddUObject(this, &AEnemyGroup::RefreshMembers);
	Member->TagsHandle = ASC->RegisterGenericGameplayTagEvent().AddUObject(this, &AEnemyGroup::HandleTagsChanged);
	Enemy->OnEndPlay.AddUniqueDynamic(this, &AEnemyGroup::HandleEnemyEndPlay);
	NotifyChanged();
	return Reservation;
}

bool AEnemyGroup::FailEnemyReservation(FGuid Reservation)
{
	InitializeRoster();
	FMember* Member = Members.Find(Reservation);
	if (!HasAuthority() || bEndingPlay || !Member || Member->bRegistered || Member->bMissing) { return false; }
	Member->bMissing = true;
	NotifyChanged();
	return true;
}

bool AEnemyGroup::CompleteEnemyRegistration()
{
	InitializeRoster();
	if (!HasAuthority() || !bInitialized || bEndingPlay) { return false; }
	if (bRegistrationComplete) { return true; }
	bRegistrationComplete = true;
	NotifyChanged();
	return true;
}

FEnemyGroupProgress AEnemyGroup::GetGroupProgress()
{
	InitializeRoster();
	RefreshMembers();
	FEnemyGroupProgress Result;
	Result.PlannedCount = Members.Num();
	Result.bRegistrationComplete = bRegistrationComplete;
	Result.bUnavailable = bEndingPlay;
	for (const auto& Pair : Members)
	{
		Result.RegisteredCount += Pair.Value.bRegistered;
		Result.DefeatedCount += Pair.Value.bDefeated;
		Result.bHasMissingMembers |= Pair.Value.bMissing;
	}
	return Result;
}

void AEnemyGroup::RefreshMembers()
{
	bool bChanged = false;
	for (auto& Pair : Members)
	{
		FMember& Member = Pair.Value;
		if (!Member.bRegistered || Member.bDefeated || Member.bMissing) { continue; }
		if (UCombatComponent* Combat = Member.Combat.Get(); Combat && Combat->IsCharacterDead())
		{ Member.bDefeated = true; bChanged = true; }
		else if (!Member.Enemy.IsValid() || Member.Enemy->IsActorBeingDestroyed() || !Member.Combat.IsValid() || !Member.AbilitySystem.IsValid())
		{ Member.bMissing = true; bChanged = true; }
	}
	if (bChanged) { NotifyChanged(); }
}

void AEnemyGroup::HandleTagsChanged(FGameplayTag, int32) { RefreshMembers(); }

void AEnemyGroup::HandleEnemyEndPlay(AActor* Enemy, EEndPlayReason::Type)
{
	for (auto& Pair : Members)
	{
		if (Pair.Value.Enemy.Get() != Enemy || Pair.Value.bDefeated) { continue; }
		// A death listener may destroy the actor before our own tag notification is dispatched.
		if (auto* Combat = Pair.Value.Combat.Get(); Combat && Combat->IsCharacterDead()) { Pair.Value.bDefeated = true; }
		else { Pair.Value.bMissing = true; }
	}
	NotifyChanged();
}

void AEnemyGroup::NotifyChanged()
{
	if (bInitializing) { return; }
	if (bNotifying) { bNotificationPending = true; return; }
	TStrongObjectPtr<AEnemyGroup> KeepAlive(this);
	TGuardValue<bool> Guard(bNotifying, true);
	do { bNotificationPending = false; OnGroupChanged.Broadcast(this); } while (bNotificationPending);
}

void AEnemyGroup::ReleaseSubscriptions()
{
	for (auto& Pair : Members)
	{
		FMember& Member = Pair.Value;
		if (auto* Enemy = Member.Enemy.Get()) { Enemy->OnEndPlay.RemoveDynamic(this, &AEnemyGroup::HandleEnemyEndPlay); }
		if (auto* Combat = Member.Combat.Get()) { Combat->OnCombatAvailabilityChanged.Remove(Member.AvailabilityHandle); }
		if (auto* ASC = Member.AbilitySystem.Get()) { ASC->RegisterGenericGameplayTagEvent().Remove(Member.TagsHandle); }
	}
}

void AEnemyGroup::CloseGroup()
{
	if (bEndingPlay) { return; }
	bEndingPlay = true;
	ReleaseSubscriptions();
	NotifyChanged();
	OnGroupChanged.Clear();
}

void AEnemyGroup::Destroyed()
{
	CloseGroup();
	Super::Destroyed();
}

void AEnemyGroup::EndPlay(const EEndPlayReason::Type Reason)
{
	CloseGroup();
	Super::EndPlay(Reason);
}
