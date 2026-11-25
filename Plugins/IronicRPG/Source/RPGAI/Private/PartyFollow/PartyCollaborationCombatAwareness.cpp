// Copyright Ironic Studio. All Rights Reserved.
#include "PartyFollow/PartyCollaborationComponent.h"
#include "CharacterSubsystem.h"
#include "Characters/CombatActorValidation.h"
#include "Characters/BaseCharacter.h"
#include "Characters/Components/CombatComponent.h"
#include "Controllers/RPGAIController.h"
#include "Components/StateTreeAIComponent.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "NativeGameplayTags.h"

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_PartyCombatSignalChanged, "AI.StateTree.PartyCombatSignalChanged");

void UPartyCollaborationComponent::InitializeCombatAwareness()
{
	if (!GetOwner() || !GetOwner()->HasAuthority()) { return; }
	if (UCombatSignalSubsystem* Signals = GetWorld()->GetSubsystem<UCombatSignalSubsystem>())
	{
		SignalSubscription = Signals->OnSignal.AddUObject(this, &ThisClass::HandleSignal);
	}
	BoundCombat = GetOwner()->FindComponentByClass<UCombatComponent>();
	if (UCombatComponent* Combat = BoundCombat.Get())
	{
		CombatSubscription = Combat->OnCombatStateChanged.AddUObject(this, &ThisClass::HandleCombatChanged);
	}
}

void UPartyCollaborationComponent::ShutdownCombatAwareness()
{
	if (UCombatSignalSubsystem* Signals = GetWorld()->GetSubsystem<UCombatSignalSubsystem>()) { Signals->OnSignal.Remove(SignalSubscription); }
	if (UCombatComponent* Combat = BoundCombat.Get()) { Combat->OnCombatStateChanged.Remove(CombatSubscription); }
	SignalTime = -1.0;
	SignalMember.Reset();
	SignalHostile.Reset();
}

bool UPartyCollaborationComponent::IsCurrentPartyMember(const ABaseCharacter* Actor) const
{
	UGameInstance* Game = GetWorld() ? GetWorld()->GetGameInstance() : nullptr;
	if (!IsValid(Actor) || !Game || Actor->GetWorld() != GetWorld()) { return false; }
	for (UCharacterSubsystem* Party : Game->GetSubsystemArrayCopy<UCharacterSubsystem>())
	{
		const TArray<ABaseCharacter*> Members = Party->GetPartyMemberInstances();
		if (Members.Contains(Cast<ABaseCharacter>(GetOwner())) && Members.Contains(Actor)) { return true; }
	}
	return false;
}

void UPartyCollaborationComponent::GetPartyCombatCandidates(TArray<AActor*>& OutCandidates) const
{
	const ABaseCharacter* Observer = Cast<ABaseCharacter>(GetOwner());
	UGameInstance* Game = GetWorld() ? GetWorld()->GetGameInstance() : nullptr;
	if (!Game || !UE::IronicRPG::Combat::IsActorAvailable(Observer) || !Observer->HasAuthority()) { return; }
	const UCombatSignalSubsystem* Signals = GetWorld()->GetSubsystem<UCombatSignalSubsystem>();
	if (!Signals) { return; }
	for (UCharacterSubsystem* Party : Game->GetSubsystemArrayCopy<UCharacterSubsystem>())
	{
		const TArray<ABaseCharacter*> Members = Party->GetPartyMemberInstances();
		if (!Members.Contains(Observer)) { continue; }
		for (ABaseCharacter* Member : Members)
		{
			for (AActor* Enemy : Signals->QueryCombatOpponents(Member))
			{
				if (UE::IronicRPG::Combat::IsActorAvailable(Enemy) && Enemy->GetWorld() == GetWorld()
					&& Observer->GetTeamAttitudeTowards(static_cast<const AActor*>(Enemy)) == ETeamAttitude::Hostile)
				{
					OutCandidates.AddUnique(Enemy);
				}
			}
		}
	}
}

bool UPartyCollaborationComponent::IsActorThreateningParty(AActor* Candidate) const
{
	const ABaseCharacter* Observer = Cast<ABaseCharacter>(GetOwner());
	const APawn* Enemy = Cast<APawn>(Candidate);
	if (!UE::IronicRPG::Combat::IsActorAvailable(Observer) || !UE::IronicRPG::Combat::IsActorAvailable(Enemy)
		|| Enemy == Observer || Enemy->GetWorld() != GetWorld()
		|| Observer->GetTeamAttitudeTowards(static_cast<const AActor*>(Enemy)) != ETeamAttitude::Hostile) { return false; }
	const UCombatComponent* Combat = Enemy->FindComponentByClass<UCombatComponent>();
	const ARPGAIController* Controller = Cast<ARPGAIController>(Enemy->GetController());
	if (!Combat || !Combat->IsRegistered() || !Combat->IsInCombat() || !IsValid(Controller) || Controller->IsActorBeingDestroyed()) { return false; }
	const ABaseCharacter* Target = Cast<ABaseCharacter>(Controller->CurrentEngagementTarget.Get());
	return UE::IronicRPG::Combat::IsActorAvailable(Target) && IsCurrentPartyMember(Target);
}

void UPartyCollaborationComponent::HandleSignal(ECombatSignalKind Kind, AActor* Source, AActor* Target)
{
	ABaseCharacter* Observer = Cast<ABaseCharacter>(GetOwner());
	// A successful player hit also supplies a clue when the explicit attack-start hook was not used.
	ABaseCharacter* Attacker = Cast<ABaseCharacter>(Source);
	if (Kind == ECombatSignalKind::Damage && Attacker && Attacker->IsPlayerControlled()
		&& IsCurrentPartyMember(Attacker) && !IsCurrentPartyMember(Cast<ABaseCharacter>(Target)))
	{
		Kind = ECombatSignalKind::AttackStarted;
	}
	const bool bPartyIsTarget = Kind == ECombatSignalKind::Damage || Kind == ECombatSignalKind::EngagementStarted;
	ABaseCharacter* Member = Cast<ABaseCharacter>(bPartyIsTarget ? Target : Source);
	AActor* Hostile = bPartyIsTarget ? Source : Target;
	if (!Observer || !Observer->HasAuthority() || !IsCurrentPartyMember(Observer) || !IsCurrentPartyMember(Member)
		|| Member->IsActorBeingDestroyed()
		|| !UE::IronicRPG::Combat::IsActorAvailable(Observer)) { return; }
	if (Kind == ECombatSignalKind::AttackStarted && !Member->IsPlayerControlled()) { return; }
	if (bPartyIsTarget && !IsValid(Hostile)) { return; }
	if (Hostile && (!UE::IronicRPG::Combat::IsActorAvailable(Hostile)
		|| Observer->GetTeamAttitudeTowards(static_cast<const AActor*>(Hostile)) != ETeamAttitude::Hostile)) { return; }
	SignalMember = Member;
	SignalHostile = Hostile;
	bHadHostileActor = Hostile != nullptr;
	SignalKind = Kind;
	SignalTime = GetWorld()->GetTimeSeconds();
	NotifyStateTree();
}

bool UPartyCollaborationComponent::TryGetCombatSignal(ECombatSignalKind& Kind, AActor*& PartyMember, AActor*& HostileActor) const
{
	Kind = ECombatSignalKind::Damage;
	PartyMember = nullptr;
	HostileActor = nullptr;
	const ABaseCharacter* Observer = Cast<ABaseCharacter>(GetOwner());
	const ABaseCharacter* Member = Cast<ABaseCharacter>(SignalMember.Get());
	if (!Observer || !Observer->HasAuthority() || !GetWorld() || SignalTime < 0.0 || !FMath::IsFinite(SignalMaxAge) || SignalMaxAge <= 0.0f
		|| GetWorld()->GetTimeSeconds() - SignalTime > SignalMaxAge || !IsCurrentPartyMember(Observer) || !IsCurrentPartyMember(Member)
		|| Member->IsActorBeingDestroyed()
		|| !UE::IronicRPG::Combat::IsActorAvailable(Observer)) { return false; }
	AActor* Hostile = SignalHostile.Get();
	if (((SignalKind == ECombatSignalKind::Damage || bHadHostileActor) && !Hostile) || (Hostile && (!UE::IronicRPG::Combat::IsActorAvailable(Hostile)
		|| Observer->GetTeamAttitudeTowards(static_cast<const AActor*>(Hostile)) != ETeamAttitude::Hostile)))
	{
		return false;
	}
	Kind = SignalKind;
	PartyMember = SignalMember.Get();
	HostileActor = Hostile;
	return true;
}

void UPartyCollaborationComponent::HandleCombatChanged(bool bInCombat)
{
	if (!bInCombat) { ClearCombatSignal(); }
}

void UPartyCollaborationComponent::ClearCombatSignal()
{
	if (SignalTime < 0.0) { return; }
	SignalTime = -1.0;
	SignalMember.Reset();
	SignalHostile.Reset();
	NotifyStateTree();
}

void UPartyCollaborationComponent::NotifyStateTree()
{
	OnSignalChanged.Broadcast();
	const APawn* Pawn = Cast<APawn>(GetOwner());
	ARPGAIController* Controller = Pawn ? Cast<ARPGAIController>(Pawn->GetController()) : nullptr;
	if (Controller) { Controller->RefreshEngagementTarget(); }
	if (Controller && Controller->StateTreeComponent->GetStateTreeRunStatus() == EStateTreeRunStatus::Running)
	{
		Controller->StateTreeComponent->SendStateTreeEvent(TAG_PartyCombatSignalChanged);
	}
}
