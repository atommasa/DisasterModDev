// Copyright Ironic Studio. All Rights Reserved.
#include "Abilities/RPGGameplayAbility.h"
#include "Abilities/AbilityTask_PlayPhaseAndWait.h"
#include "Targeting/AbilityTask_ApproachActionTarget.h"
#include "Characters/Components/RPGCharacterMovementComponent.h"
#include "Characters/BaseCharacter.h"
#include "Targeting/AbilityTask_MeleeContactWindow.h"
#include "GameFramework/Controller.h"

void URPGGameplayAbility::BeginActionTargetingPhase(UAbilityTask_PlayPhaseAndWait* Phase)
{
	if (!Phase || ActionTargetingPhase.Get() == Phase || !IsActive() || bIsEndingRPGAbility || !bDidStartActivation) { return; }
	StopActionTargetApproach();
	StopActionTargetContact();
	bContactAttempted = false;
	ActionTargetingPhase = Phase;
	bApproachAttempted = false;
}

UAbilityTask_ApproachActionTarget* URPGGameplayAbility::StartActionTargetApproach()
{
	if (!IsActive() || bIsEndingRPGAbility || !bDidStartActivation || bApproachAttempted) { return nullptr; }
	bApproachAttempted = true;
	if (!AbilityAsset || !AbilityAsset->GetTargetingProfile() || !AbilityAsset->GetApproachAssistSettings().bEnabled) { return nullptr; }
	ActionApproachTask = UAbilityTask_ApproachActionTarget::Create(this, CastingMovementComponent.Get(), CastingMovementLockHandle,
		Cast<ACharacter>(ActionTarget.Get()), AbilityAsset->GetTargetingProfile(), AbilityAsset->GetApproachAssistSettings());
	UAbilityTask_ApproachActionTarget* Task = ActionApproachTask;
	Task->ReadyForActivation();
	return Task;
}

void URPGGameplayAbility::StopActionTargetApproach()
{
	if (ActionApproachTask) { ActionApproachTask->EndTask(); }
}

FAbilityApproachStatus URPGGameplayAbility::GetActionApproachStatus() const
{
	return ActionApproachTask ? ActionApproachTask->GetApproachStatus() : FAbilityApproachStatus();
}

UAbilityTask_MeleeContactWindow* URPGGameplayAbility::StartActionTargetContact()
{
	if (bContactAttempted || !IsActive() || bIsEndingRPGAbility || !bDidStartActivation) { return nullptr; }
	bContactAttempted = true;
	ABaseCharacter* Avatar = GetAvatarBaseCharacter();
	if (!Avatar || !Avatar->GetController() || !Avatar->GetController()->IsPlayerController() || !AbilityAsset
		|| !AbilityAsset->GetApproachAssistSettings().bEnabled || !AbilityAsset->GetApproachAssistSettings().bCoordinateMeleeContact
		|| !ActionTarget.IsValid() || !IsActionTargetCurrent()) { return nullptr; }
	ActionContactTask = UAbilityTask_MeleeContactWindow::Create(this, ActionTarget.Get(), AbilityAsset->GetTargetingProfile(),
		AbilityAsset->GetApproachAssistSettings());
	UAbilityTask_MeleeContactWindow* Task = ActionContactTask;
	Task->ReadyForActivation();
	return Task;
}

void URPGGameplayAbility::StopActionTargetContact()
{
	if (ActionContactTask) { ActionContactTask->EndTask(); }
}
