// Copyright Ironic Studio. All Rights Reserved.
#include "StateTree/StateTreeMeleeAttackTask.h"
#include "Abilities/RPGGameplayAbility.h"
#include "Characters/CombatActorValidation.h"
#include "StateTree/CombatSlotNavigation.h"
#include "StateTree/MeleeAbilityExecution.h"
#include "StateTree/MeleeContactSubsystem.h"
#include "StateTree/StrafeLocalSteering.h"
#include "StateTree/StrafeSlotSubsystem.h"
#include "Characters/Components/CombatComponent.h"
#include "Controllers/RPGAIController.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "StateTreeExecutionContext.h"
#include "Tasks/AITask_MoveTo.h"

#include "StateTree/AbilityPreparation.h"

namespace
{
	bool IsUnavailable(AActor* Actor)
	{
		return !UE::IronicRPG::Combat::IsActorAvailable(Actor);
	}

	bool CanUseAttackTokens(ACharacter* Character, const URPGAbilitySystemComponent* ASC, AActor* ExplicitTarget,
		AAIController* AIController, const FRPGId& AbilityId)
	{
		const ARPGAIController* Controller = Cast<ARPGAIController>(AIController);
		AActor* Target = ExplicitTarget ? ExplicitTarget : Controller ? Controller->CurrentEngagementTarget.Get() : nullptr;
		int32 Cost = 0;
		if (!Character || !Character->HasAuthority() || IsUnavailable(Character) || !IsValid(Target) || IsUnavailable(Target)
			|| !ASC || !UE::IronicRPG::Melee::GetAttackTokenCost(*ASC, AbilityId, Cost)) { return false; }
		const UCombatComponent* Combat = Character->FindComponentByClass<UCombatComponent>();
		return Cost == 0 || (Combat && Combat->CanAcquireAttackTokens(Target, Cost));
	}
}

FStateTreeMeleeAttackTask::FStateTreeMeleeAttackTask()
{
	bShouldStateChangeOnReselect = false;
	bShouldCopyBoundPropertiesOnExitState = false;
}

EStateTreeRunStatus FStateTreeMeleeAttackTask::EnterState(
	FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	return UE::IronicRPG::AbilityUse::FPreparationAccess::Begin(Context.GetInstanceData(*this));
}

EStateTreeRunStatus FStateTreeMeleeAttackTask::Tick(FStateTreeExecutionContext& Context, float DeltaTime) const
{
	return UE::IronicRPG::AbilityUse::FPreparationAccess::Update(Context.GetInstanceData(*this), DeltaTime);
}

void FStateTreeMeleeAttackTask::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	UE::IronicRPG::AbilityUse::FPreparationAccess::Cancel(Context.GetInstanceData(*this));
}

bool FStateTreeMeleeAbilityReadyCondition::TestCondition(FStateTreeExecutionContext& Context) const
{
	const FInstanceDataType& Data = Context.GetInstanceData(*this);
	ACharacter* Character = IsValid(Data.AIController) ? Cast<ACharacter>(Data.AIController->GetPawn()) : nullptr;
	URPGAbilitySystemComponent* ASC = Character ? Character->FindComponentByClass<URPGAbilitySystemComponent>() : nullptr;
	return Character && Character->HasAuthority() && !IsUnavailable(Character) && ASC
		&& ASC->AbilityActorInfo.IsValid() && ASC->AbilityActorInfo->AvatarActor.Get() == Character
		&& Data.AbilityId.IsValid() && UE::IronicRPG::Melee::FindReadyAbility(*ASC, Data.AbilityId)
		&& CanUseAttackTokens(Character, ASC, Data.TargetActor, Data.AIController, Data.AbilityId);
}

bool FStateTreeAttackTokenAvailableCondition::TestCondition(FStateTreeExecutionContext& Context) const
{
	const FInstanceDataType& Data = Context.GetInstanceData(*this);
	ACharacter* Character = IsValid(Data.AIController) ? Cast<ACharacter>(Data.AIController->GetPawn()) : nullptr;
	const URPGAbilitySystemComponent* ASC = Character ? Character->FindComponentByClass<URPGAbilitySystemComponent>() : nullptr;
	return CanUseAttackTokens(Character, ASC, Data.TargetActor, Data.AIController, Data.AbilityId);
}
