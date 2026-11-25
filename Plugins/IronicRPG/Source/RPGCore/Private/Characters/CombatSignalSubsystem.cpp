// Copyright Ironic Studio. All Rights Reserved.
#include "Characters/CombatSignalSubsystem.h"
#include "GameFramework/Actor.h"

FCombatParticipationInfo UCombatSignalSubsystem::QueryCombatParticipation(AActor* Character) const
{
	return CombatParticipationProvider.IsBound() ? CombatParticipationProvider.Execute(Character) : FCombatParticipationInfo();
}

void UCombatSignalSubsystem::NotifyCombatContextChanged()
{
	OnCombatContextChanged.Broadcast();
}

bool UCombatSignalSubsystem::Report(ECombatSignalKind Kind, AActor* Source, AActor* Target)
{
	if (!IsValid(Source) || Source->IsActorBeingDestroyed() || !Source->HasAuthority() || Source->GetWorld() != GetWorld()) { return false; }
	if (Target && (!IsValid(Target) || Target->IsActorBeingDestroyed() || Target->GetWorld() != GetWorld() || Target == Source)) { return false; }
	if ((Kind == ECombatSignalKind::Damage || Kind == ECombatSignalKind::EngagementStarted) && !Target) { return false; }
	if (Kind != ECombatSignalKind::Damage && Kind != ECombatSignalKind::AttackStarted
		&& Kind != ECombatSignalKind::EngagementStarted) { return false; }
	OnSignal.Broadcast(Kind, Source, Target);
	return true;
}

void UCombatSignalSubsystem::ReportAICombatTarget(AActor* Character, AActor* Target)
{
	if (!IsValid(Character) || !Character->HasAuthority() || Character->GetWorld() != GetWorld()) { return; }
	OnAICombatTargetChanged.Broadcast(Character, Target);
}

AActor* UCombatSignalSubsystem::QueryCombatTarget(AActor* Character) const
{
	return CombatTargetProvider.IsBound() ? CombatTargetProvider.Execute(Character) : nullptr;
}

TArray<AActor*> UCombatSignalSubsystem::QueryCombatOpponents(AActor* Character) const
{
	return CombatOpponentsProvider.IsBound() ? CombatOpponentsProvider.Execute(Character) : TArray<AActor*>();
}

bool UCombatSignalSubsystem::IsCombatTargetPinned(AActor* Character) const
{
	return CombatTargetPinnedProvider.IsBound() && CombatTargetPinnedProvider.Execute(Character);
}

