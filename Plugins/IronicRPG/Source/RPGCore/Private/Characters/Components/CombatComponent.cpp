// Copyright Ironic Studio. All Rights Reserved.


#include "Characters/Components/CombatComponent.h"
#include "AI/CombatTerritoryComponent.h"
#include "Characters/CombatSignalSubsystem.h"
#include "AIController.h"
#include "Animation/AnimInstance.h"
#include "Characters/Components/RPGCharacterMovementComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/Controller.h"
#include "Perception/AISense_Damage.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Components/CapsuleComponent.h"

#include "Characters/Attributes/CombatAttributeSet.h"

#include "AbilitySystemBlueprintLibrary.h"
#include "AbilitySystemComponent.h"
#include "TimerManager.h"

bool UCombatComponent::RequestEnterCombat()
{
    const AActor* Owner = GetOwner();
	if (const UCombatTerritoryComponent* Territory = UCombatTerritoryComponent::Find(Owner))
	{
		if (Territory->IsReturning()) { return false; }
	}
    if (!Owner || !Owner->HasAuthority() || bInCombat || bDeathRequested || IsCharacterDead())
    {
        return false;
    }

    bInCombat = true;
    OnCombatStateChanged.Broadcast(true);

    RefreshCombatTokens();

    return true;
}

void UCombatComponent::RequestDeath(const FAttributeEventContext& DeathEventContext)
{
    if (bDeathRequested)
    {
        return;
	}

    if (IsCharacterDead())
    {
        return;
    }

    AActor* Owner = GetOwner();
    if (!Owner)
    {
        return;
    }

    UE_LOG(LogTemp, Display, TEXT("[DEBUG-DEATH-20261015] RequestDeath Owner=%s Old=%.3f New=%.3f Delta=%.3f"),
        *GetNameSafe(Owner), DeathEventContext.OldValue, DeathEventContext.NewValue, DeathEventContext.Delta);
	UCombatSignalSubsystem* Signals = Owner->HasAuthority() && GetWorld() ? GetWorld()->GetSubsystem<UCombatSignalSubsystem>() : nullptr;
	const FCombatParticipationInfo Participation = Signals && Signals->OnDeathRequested.IsBound()
		? Signals->QueryCombatParticipation(Owner) : FCombatParticipationInfo();
    bDeathRequested = true;
	DeathPresentationId = FGuid::NewGuid();
	DeathPresentationAnimInstance.Reset();
	DeathPresentationMontageId = INDEX_NONE;
	bDeathPresentationClaimed = false;
	bDeathPresentationReported = false;
	const FGuid RequestId = DeathPresentationId;
	if (Signals) { Signals->OnDeathRequested.Broadcast(Owner, RequestId, Participation); }
    OnCombatAvailabilityChanged.Broadcast();
	if (!bDeathRequested || DeathPresentationId != RequestId || !IsValid(Owner) || Owner->IsActorBeingDestroyed()) { return; }
    RequestExitCombat();
    ClearAttackTokens();

    FGameplayEventData EventData = DeathEventContext.ToGameplayEventData();
    EventData.EventTag = DeathEventTag;

    UAbilitySystemBlueprintLibrary::SendGameplayEventToActor(
        Owner,
        DeathEventTag,
        EventData
    );
	if (!bDeathPresentationClaimed) { FinishDeathPresentation(RequestId, false); }
}

FGuid UCombatComponent::ClaimDeathPresentation(FGameplayTag EventTag)
{
	if (!bDeathRequested || bDeathPresentationClaimed || bDeathPresentationReported || !EventTag.IsValid() || EventTag != DeathEventTag)
	{
		return {};
	}
	bDeathPresentationClaimed = true;
	return DeathPresentationId;
}

void UCombatComponent::SetDeathPresentationMontage(FGuid RequestId, UAnimInstance& AnimInstance, int32 MontageInstanceId)
{
	if (RequestId == DeathPresentationId && bDeathPresentationClaimed && !bDeathPresentationReported)
	{
		DeathPresentationAnimInstance = &AnimInstance;
		DeathPresentationMontageId = MontageInstanceId;
	}
}

void UCombatComponent::NotifyDeathPresentationMontage(UAnimInstance* AnimInstance, int32 MontageInstanceId)
{
	if (AnimInstance && DeathPresentationAnimInstance.Get() == AnimInstance && MontageInstanceId != INDEX_NONE &&
		MontageInstanceId == DeathPresentationMontageId)
	{
		FinishDeathPresentation(DeathPresentationId, true);
	}
}

void UCombatComponent::FinishDeathPresentation(FGuid RequestId, bool bPresented)
{
	if (!RequestId.IsValid() || RequestId != DeathPresentationId || bDeathPresentationReported) { return; }

	bDeathPresentationReported = true;
	DeathPresentationAnimInstance.Reset();
	DeathPresentationMontageId = INDEX_NONE;
	OnDeathPresentationReady.Broadcast(RequestId, bPresented);
}

void UCombatComponent::FinishDeath()
{
    bDeathRequested = false;
	ReleaseDeathPositionIfAlive();
    OnCombatAvailabilityChanged.Broadcast();

    // OnDeathFinished.Broadcast();
}

void UCombatComponent::HoldDeathPosition(FGuid RequestId)
{
	if (!RequestId.IsValid() || RequestId != DeathPresentationId || !bDeathRequested) { return; }
	const auto* Character = Cast<ACharacter>(GetOwner());
	auto* Movement = Character ? Cast<URPGCharacterMovementComponent>(Character->GetCharacterMovement()) : nullptr;
	if (!Movement || DeathMovementLock.IsValid()) { return; }
	if (auto* AI = Cast<AAIController>(Character->GetController())) { AI->StopMovement(); }
	Movement->ConsumeInputVector();
	Movement->StopActiveMovement();
	Movement->StopMovementImmediately();
	Movement->AcquireCastingMovementLock(this, DeathMovementLock);
}

void UCombatComponent::ReleaseDeathPositionIfAlive()
{
	if (!DeathMovementLock.IsValid() || bReviveRequested || IsCharacterDown() || IsCharacterReviving()) { return; }
	const auto* Character = Cast<ACharacter>(GetOwner());
	if (auto* Movement = Character ? Cast<URPGCharacterMovementComponent>(Character->GetCharacterMovement()) : nullptr)
	{
		Movement->ReleaseCastingMovementLock(this, DeathMovementLock);
	}
	DeathMovementLock.Invalidate();
}

bool UCombatComponent::IsCharacterDown() const
{
	if (IsDeathRequested() || IsCharacterDead()) { return true; }

	const UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(GetOwner());
	const UCombatAttributeSet* Attributes = ASC ? ASC->GetSet<UCombatAttributeSet>() : nullptr;
	return Attributes && Attributes->GetHealth() <= 0.f;
}

bool UCombatComponent::IsCharacterDead() const
{
    AActor* Owner = GetOwner();
    if (!Owner)
    {
        return false;
    }

    const UAbilitySystemComponent* AbilitySystemComponent = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Owner);
    if (!AbilitySystemComponent)
    {
        return false;
    }

    return AbilitySystemComponent->HasMatchingGameplayTag(DeadTag) || AbilitySystemComponent->HasMatchingGameplayTag(DyingTag);
}

bool UCombatComponent::IsCharacterStateDying() const
{
    AActor* Owner = GetOwner();
    if (!Owner)
    {
        return false;
    }

    const UAbilitySystemComponent* AbilitySystemComponent = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Owner);
    if (!AbilitySystemComponent)
    {
        return false;
    }

    return AbilitySystemComponent->HasMatchingGameplayTag(DyingTag) && !AbilitySystemComponent->HasMatchingGameplayTag(DeadTag);
}

bool UCombatComponent::IsCharacterStateDead() const
{
    AActor* Owner = GetOwner();
    if (!Owner)
    {
        return false;
    }

    const UAbilitySystemComponent* AbilitySystemComponent = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Owner);
    if (!AbilitySystemComponent)
    {
        return false;
    }

    return AbilitySystemComponent->HasMatchingGameplayTag(DeadTag) && !AbilitySystemComponent->HasMatchingGameplayTag(DyingTag);
}

void UCombatComponent::RequestRevive(const FAttributeEventContext& ReviveEventContext)
{
    if (bReviveRequested)
    {
        return;
    }

    if (IsCharacterReviving())
    {
        return;
    }

    if (!IsCharacterStateDead())
    {
        return;
    }

    AActor* Owner = GetOwner();
    if (!Owner)
    {
        return;
    }

    bReviveRequested = true;

    FGameplayEventData EventData = ReviveEventContext.ToGameplayEventData();
    EventData.EventTag = ReviveEventTag;

    // The effect context may not contain the target current state tags.
    // GA_Revive requires Character.State.Dead in the event target tags.
    if (const UAbilitySystemComponent* ASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Owner))
    {
        EventData.TargetTags = ASC->GetOwnedGameplayTags();
    }

    UAbilitySystemBlueprintLibrary::SendGameplayEventToActor(
        Owner,
        ReviveEventTag,
        EventData
	);
}

void UCombatComponent::FinishRevive()
{
    bReviveRequested = false;
	if (UWorld* World = GetWorld(); World && DeathMovementLock.IsValid())
	{
		World->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this]
		{
			ReleaseDeathPositionIfAlive();
			if (!DeathMovementLock.IsValid() && GetWorld())
			{
				if (auto* Signals = GetWorld()->GetSubsystem<UCombatSignalSubsystem>()) { Signals->OnReviveCompleted.Broadcast(GetOwner()); }
			}
		}));
	}
	OnCombatAvailabilityChanged.Broadcast();
	// OnReviveFinished.Broadcast();
}

bool UCombatComponent::IsCharacterReviving() const
{
    AActor* Owner = GetOwner();
    if (!Owner)
    {
        return false;
    }

    const UAbilitySystemComponent* AbilitySystemComponent = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Owner);
    if (!AbilitySystemComponent)
    {
        return false;
    }

    return AbilitySystemComponent->HasMatchingGameplayTag(RevivingTag);
}

void UCombatComponent::InitializePostDeathHitReaction()
{
    if (!bAllowPostDeathHitReaction || bPostDeathHitReactActive)
    {
        return;
    }

    // PostDeathHitReactCount = 0;
	bPostDeathHitReactActive = true;
}

void UCombatComponent::EndPostDeathHitReaction()
{
    bPostDeathHitReactActive = false;
}

bool UCombatComponent::CanReceivePostDeathHitReaction() const
{
	return bAllowPostDeathHitReaction &&
        bPostDeathHitReactActive &&
        // PostDeathHitReactCount < MaxPostDeathHitReactCount &&
        IsCharacterStateDying();
}

bool UCombatComponent::ReportAttackStarted(AActor* IntendedTarget)
{
    if (!IsRegistered() || bDeathRequested || IsCharacterDead() || !GetWorld()) { return false; }
    UCombatSignalSubsystem* Signals = GetWorld()->GetSubsystem<UCombatSignalSubsystem>();
    return Signals && Signals->Report(ECombatSignalKind::AttackStarted, GetOwner(), IntendedTarget);
}

void UCombatComponent::HandleDamage(const FAttributeEventContext& DamageEventContext)
{
    RequestHitReaction(DamageEventContext);

    AActor* Owner = GetOwner();
    AActor* Source = DamageEventContext.SourceActor.Get();
    if (const AController* SourceController = Cast<AController>(Source))
    {
        Source = SourceController->GetPawn();
    }

    const float EffectiveDamage = FMath::Max(0.0f, -DamageEventContext.Delta);
    if (!IsValid(Owner) || !Owner->HasAuthority() || !IsValid(Source) || Source == Owner || EffectiveDamage <= 0.0f)
    {
        return;
    }

    UAISense_Damage::ReportDamageEvent(this, Owner, Source, EffectiveDamage, Source->GetActorLocation(), Owner->GetActorLocation(), NAME_None);
    if (UCombatSignalSubsystem* Signals = GetWorld()->GetSubsystem<UCombatSignalSubsystem>())
    {
        Signals->Report(ECombatSignalKind::Damage, Source, Owner);
    }
}

void UCombatComponent::RequestHitReaction(const FAttributeEventContext& HitEventContext)
{
    if (bDeathRequested || IsCharacterDead())
    {
        UE_LOG(LogTemp, Display,
            TEXT("[DEBUG-DEATH-20261015] HitRequest Owner=%s Pending=%d Dying=%d Dead=%d PostWindow=%d AllowedPost=%d Delta=%.3f"),
            *GetNameSafe(GetOwner()), bDeathRequested, IsCharacterStateDying(), IsCharacterStateDead(),
            bPostDeathHitReactActive, CanReceivePostDeathHitReaction(), HitEventContext.Delta);
    }
    if (CanReceivePostDeathHitReaction())
    {
		// PostDeathHitReactCount++;
    }
    /*else if (bPostDeathHitReactActive)
    {
        return;
    }*/
    else if (IsCharacterDead())
    {
        return;
    }

    AActor* Owner = GetOwner();
    if (!Owner)
    {
        return;
    }

	bHitReactionRequested = true;

    FGameplayEventData EventData = HitEventContext.ToGameplayEventData();
    EventData.EventTag = HitReactionEventTag;

    UAbilitySystemBlueprintLibrary::SendGameplayEventToActor(
        Owner,
        HitReactionEventTag,
        EventData
    );
}

void UCombatComponent::FinishHitReaction()
{
	bHitReactionRequested = false;
}
