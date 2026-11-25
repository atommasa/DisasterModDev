// Copyright Ironic Studio. All Rights Reserved.
#include "Targeting/AbilityTask_ApproachActionTarget.h"
#include "Characters/Components/RPGCharacterMovementComponent.h"
#include "Targeting/CombatTargetingProfile.h"
#include "Abilities/GameplayAbility.h"
#include "AbilitySystemComponent.h"
#include "GameFramework/Character.h"

UAbilityTask_ApproachActionTarget::UAbilityTask_ApproachActionTarget(const FObjectInitializer& Initializer) : Super(Initializer)
{
	bTickingTask = true;
}

UAbilityTask_ApproachActionTarget* UAbilityTask_ApproachActionTarget::Create(UGameplayAbility* Owner, URPGCharacterMovementComponent* InMovement,
	FGuid InCastingHandle, ACharacter* InTarget, const UCombatTargetingProfile* InProfile, const FAbilityApproachAssistSettings& InSettings)
{
	auto* Task = NewAbilityTask<UAbilityTask_ApproachActionTarget>(Owner);
	Task->Movement = InMovement;
	Task->CastingHandle = InCastingHandle;
	Task->Target = InTarget;
	Task->Profile = InProfile;
	Task->Settings = InSettings;
	return Task;
}

void UAbilityTask_ApproachActionTarget::Activate()
{
	Super::Activate();
	Avatar = Ability ? Cast<ACharacter>(Ability->GetAvatarActorFromActorInfo()) : nullptr;
	if (!Avatar.IsValid() || !Movement.IsValid() || Movement->GetCharacterOwner() != Avatar.Get())
	{
		LastStatus.Result = EAbilityApproachResult::Unsupported;
		EndTask();
		return;
	}
	LastStatus.Result = Movement->BeginActionApproach(Ability, CastingHandle, Target.Get(), Profile.Get(), Settings, ApproachHandle);
	if (LastStatus.Result != EAbilityApproachResult::Active) { EndTask(); return; }
	if (Settings.StopEventTag.IsValid() && AbilitySystemComponent.IsValid())
	{
		StopEventHandle = AbilitySystemComponent->GenericGameplayEventCallbacks.FindOrAdd(Settings.StopEventTag)
			.AddUObject(this, &ThisClass::OnStopEvent);
	}
}

void UAbilityTask_ApproachActionTarget::TickTask(float DeltaTime)
{
	Super::TickTask(DeltaTime);
	if (!Ability || Ability->GetAvatarActorFromActorInfo() != Avatar.Get() || !Movement.IsValid()
		|| !Movement->IsActive() || !Movement->IsComponentTickEnabled())
	{
		LastStatus.Result = EAbilityApproachResult::OwnershipLost;
		EndTask();
		return;
	}
	LastStatus = Movement->GetActionApproachStatus(Ability, ApproachHandle);
	if (LastStatus.Result != EAbilityApproachResult::Active) { EndTask(); }
}

FAbilityApproachStatus UAbilityTask_ApproachActionTarget::GetApproachStatus() const
{
	return GetState() != EGameplayTaskState::Finished && Movement.IsValid() && ApproachHandle.IsValid()
		? Movement->GetActionApproachStatus(Ability, ApproachHandle) : LastStatus;
}

void UAbilityTask_ApproachActionTarget::OnStopEvent(const FGameplayEventData* Payload) { EndTask(); }

void UAbilityTask_ApproachActionTarget::OnDestroy(bool bAbilityEnded)
{
	if (AbilitySystemComponent.IsValid() && Settings.StopEventTag.IsValid())
	{
		if (auto* Delegate = AbilitySystemComponent->GenericGameplayEventCallbacks.Find(Settings.StopEventTag)) { Delegate->Remove(StopEventHandle); }
	}
	if (Movement.IsValid() && ApproachHandle.IsValid())
	{
		Movement->StopActionApproach(Ability, ApproachHandle);
		const FAbilityApproachStatus Final = Movement->GetActionApproachStatus(Ability, ApproachHandle);
		if (LastStatus.Result == EAbilityApproachResult::Active) { LastStatus = Final; }
		else { LastStatus.TravelDistance = Final.TravelDistance; }
	}
	Super::OnDestroy(bAbilityEnded);
}
