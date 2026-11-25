// Copyright Ironic Studio. All Rights Reserved.
#include "StateTree/AbilityPreparation.h"
#include "AI/CombatTerritoryComponent.h"
#include "Abilities/RPGGameplayAbility.h"
#include "Characters/CombatActorValidation.h"
#include "Characters/BaseCharacter.h"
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


namespace
{
	bool IsUnavailable(AActor* Actor)
	{
		return !UE::IronicRPG::Combat::IsActorAvailable(Actor);
	}

	void StopMeleeMove(FStateTreeMeleeAttackInstanceData& Data)
	{
		if (Data.bImmediate) { return; }
		if (Data.MoveTask && Data.MoveTask->GetState() != EGameplayTaskState::Finished) { Data.MoveTask->ExternalCancel(); }
		Data.MoveTask = nullptr;
		if (ACharacter* Character = Data.BoundCharacter.Get())
		{
			Character->GetWorld()->GetSubsystem<UStrafeSlotSubsystem>()->ReleaseLocalGoal(Character);
		}
	}

	float MinimumDistance(const ACharacter& Character, const AActor& Target, float Padding)
	{
		const ACharacter* TargetCharacter = Cast<ACharacter>(&Target);
		return Character.GetCapsuleComponent()->GetScaledCapsuleRadius() + Padding
			+ (TargetCharacter ? TargetCharacter->GetCapsuleComponent()->GetScaledCapsuleRadius() : 0.0f);
	}

	bool HasAttackLine(ACharacter& Character, AActor& Target)
	{
		FCollisionQueryParams Params(SCENE_QUERY_STAT(MeleeAttackLine), false, &Character);
		FHitResult Hit;
		return !Character.GetWorld()->LineTraceSingleByChannel(Hit, Character.GetActorLocation(), Target.GetActorLocation(), ECC_Visibility, Params)
			|| Hit.GetActor() == &Target;
	}
}

namespace UE::IronicRPG::AbilityUse
{
using FInstanceDataType = FStateTreeMeleeAttackInstanceData;
void FPreparationAccess::Cleanup(FInstanceDataType& Data)
{
	const ABaseCharacter* Avatar = Cast<ABaseCharacter>(Data.BoundCharacter.Get());
	const bool bPlayerHandoff = Avatar && Avatar->IsPlayerControlHandoffInProgress()
		&& UE::IronicRPG::Combat::IsActorAvailable(Avatar) && Data.Phase == EMeleeAttackPhase::Execute;
	if (ACharacter* Character = Data.BoundCharacter.Get())
	{
		Character->GetWorld()->GetSubsystem<UMeleeContactSubsystem>()->End(Data.ContactHandle);
	}
	Data.ContactHandle.Invalidate();
	StopMeleeMove(Data);
	auto Activation = MoveTemp(Data.Execution);
	const TWeakObjectPtr<UCombatComponent> TokenOwner = Data.BoundCombat;
	FAttackTokenHandle Token = Data.AttackToken;
	Data.AttackToken = FAttackTokenHandle();
	Data.BoundCombat.Reset();
	if (ACharacter* Character = Data.BoundCharacter.Get())
	{
		if (!Data.bImmediate) { Character->GetWorld()->GetSubsystem<UStrafeSlotSubsystem>()->Release(Character); }
		if (Data.bConfigured)
		{
			UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
			if (FMath::IsNearlyEqual(Movement->MaxWalkSpeed, Data.ApproachSpeed)) { Movement->MaxWalkSpeed = Data.PreviousSpeed; }
			Movement->bOrientRotationToMovement = Data.bPreviousOrientToMovement;
			Movement->bUseControllerDesiredRotation = Data.bPreviousControllerRotation;
		}
	}
	if (AAIController* Controller = Data.BoundController.Get())
	{
		if (Data.bConfigured && Controller->GetFocusActorForPriority(EAIFocusPriority::Gameplay) == Data.BoundTarget.Get()
			&& (Data.BoundTarget.IsValid() || !FAISystem::IsValidLocation(Controller->GetFocalPointForPriority(EAIFocusPriority::Gameplay))))
		{
			Controller->ClearFocus(EAIFocusPriority::Gameplay);
			if (Data.PreviousFocus.IsValid()) { Controller->SetFocus(Data.PreviousFocus.Get()); }
			else if (FAISystem::IsValidLocation(Data.PreviousFocalPoint)) { Controller->SetFocalPoint(Data.PreviousFocalPoint); }
		}
	}
	Data.bConfigured = false;
	Data.BoundCharacter.Reset();
	Data.BoundController.Reset();
	Data.BoundTarget.Reset();
	Data.BoundASC.Reset();
	Data.SlotIndex = INDEX_NONE;
	// Cancellation may synchronously start another action. Finish our preparation cleanup first.
	if (Activation)
	{
		if (bPlayerHandoff) { Activation->Detach(); }
		else { Activation->CancelOwnedAbility(); }
	}
	if (UCombatComponent* Combat = TokenOwner.Get()) { Combat->ReleaseAttackTokens(Token); }
	// An uncancellable activation retains its token in CombatComponent until actual GAS end.
}

EStateTreeRunStatus FPreparationAccess::Fail(FInstanceDataType& Data, EMeleeAttackFailure Reason)
{
	Data.FailureReason = Reason;
	Cleanup(Data);
	return EStateTreeRunStatus::Failed;
}

EStateTreeRunStatus FPreparationAccess::Begin(FInstanceDataType& Data)
{
	Cleanup(Data);
	Data.FailureReason = EMeleeAttackFailure::None;
	Data.Phase = EMeleeAttackPhase::Approach;
	Data.Elapsed = 0.0f;
	Data.MoveTimeRemaining = 0.0f;
	const bool bValid = Data.AbilityId.IsValid() && FMath::IsFinite(Data.ExecutionTimeout) && Data.ExecutionTimeout >= 0.1f
		&& (Data.bImmediate || (FMath::IsFinite(Data.AttackRange) && Data.AttackRange > 0.0f
		&& FMath::IsFinite(Data.ApproachSpeed) && Data.ApproachSpeed > 0.0f
		&& FMath::IsFinite(Data.ApproachTimeout) && Data.ApproachTimeout >= 0.1f
		&& FMath::IsFinite(Data.ExecutionTimeout) && Data.ExecutionTimeout >= 0.1f
		&& FMath::IsFinite(Data.MoveUpdateInterval) && Data.MoveUpdateInterval >= 0.05f
		&& FMath::IsFinite(Data.FacingTolerance) && Data.FacingTolerance >= 0.0f && Data.FacingTolerance <= 90.0f
		&& FMath::IsFinite(Data.SlotPadding) && Data.SlotPadding >= 0.0f
		&& Data.PreferredSlotIndex >= INDEX_NONE && Data.PreferredSlotIndex < UE::IronicRPG::Strafe::SlotCount));
	if (!bValid) { return Fail(Data, EMeleeAttackFailure::InvalidConfiguration); }
	ACharacter* Character = IsValid(Data.AIController) ? Cast<ACharacter>(Data.AIController->GetPawn()) : nullptr;
	URPGAbilitySystemComponent* ASC = Character ? Character->FindComponentByClass<URPGAbilitySystemComponent>() : nullptr;
	if (!Character || !Character->HasAuthority() || !ASC || !ASC->AbilityActorInfo.IsValid()
		|| ASC->AbilityActorInfo->AvatarActor.Get() != Character) { return Fail(Data, EMeleeAttackFailure::InvalidContext); }
	Data.EffectiveAttackRange = Data.AttackRange;
	if (const FAbilityData* Learned = ASC->GetLearnedAbilities().Find(Data.AbilityId))
	{
		if (Learned->AbilityAsset && Learned->AbilityAsset->GetTargetingProfile())
		{
			Data.EffectiveAttackRange = Learned->AbilityAsset->GetStartRange();
			if (!FMath::IsFinite(Data.EffectiveAttackRange) || Data.EffectiveAttackRange <= 0.0f
				|| !Learned->AbilityAsset->GetTargetingProfile()->IsConfigurationValid()
				|| Data.EffectiveAttackRange > Learned->AbilityAsset->GetTargetingProfile()->AcquisitionRange)
			{
				return Fail(Data, EMeleeAttackFailure::InvalidConfiguration);
			}
		}
	}
	if ((!IsValid(Data.TargetActor) || Data.TargetActor == Character) && !Data.bImmediate) { return Fail(Data, EMeleeAttackFailure::NoTarget); }
	if (!Data.bImmediate && Data.EffectiveAttackRange <= MinimumDistance(*Character, *Data.TargetActor, Data.SlotPadding) + 10.0f)
	{
		return Fail(Data, EMeleeAttackFailure::InvalidConfiguration);
	}
	Data.BoundCharacter = Character;
	Data.BoundController = Data.AIController;
	Data.BoundTarget = Data.TargetActor;
	Data.BoundASC = ASC;
	Data.BoundAbilityId = Data.AbilityId;
	if (IsUnavailable(Character) || (Data.TargetActor && IsUnavailable(Data.TargetActor))) { return Fail(Data, EMeleeAttackFailure::OwnerUnavailable); }
	if (!UE::IronicRPG::Melee::FindReadyAbility(*ASC, Data.AbilityId)) { return Fail(Data, EMeleeAttackFailure::AbilityUnavailable); }
	int32 TokenCost = 0;
	if (!UE::IronicRPG::Melee::GetAttackTokenCost(*ASC, Data.AbilityId, TokenCost))
	{
		return Fail(Data, EMeleeAttackFailure::InvalidConfiguration);
	}
	if (TokenCost > 0)
	{
		UCombatComponent* Combat = Character->FindComponentByClass<UCombatComponent>();
		if (!Combat || !IsValid(Data.TargetActor)) { return Fail(Data, EMeleeAttackFailure::InvalidContext); }
		Data.BoundCombat = Combat;
		if (!Combat->TryAcquireAttackTokens(Data.TargetActor, TokenCost, Data.AttackToken))
		{
			return Fail(Data, EMeleeAttackFailure::TokenUnavailable);
		}
	}
	if (Data.bImmediate) { return Update(Data, 0.0f); }
	UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
	Data.PreviousSpeed = Movement->MaxWalkSpeed;
	Data.bPreviousOrientToMovement = Movement->bOrientRotationToMovement;
	Data.bPreviousControllerRotation = Movement->bUseControllerDesiredRotation;
	Data.PreviousFocus = Data.AIController->GetFocusActorForPriority(EAIFocusPriority::Gameplay);
	Data.PreviousFocalPoint = Data.AIController->GetFocalPointForPriority(EAIFocusPriority::Gameplay);
	Movement->MaxWalkSpeed = Data.ApproachSpeed;
	Movement->bOrientRotationToMovement = false;
	Movement->bUseControllerDesiredRotation = true;
	Data.AIController->SetFocus(Data.TargetActor);
	Data.bConfigured = true;
	return Update(Data, 0.0f);
}

EStateTreeRunStatus FPreparationAccess::Update(FInstanceDataType& Data, float DeltaTime)
{
	ACharacter* Character = Data.BoundCharacter.Get();
	AAIController* Controller = Data.BoundController.Get();
	URPGAbilitySystemComponent* ASC = Data.BoundASC.Get();
	if (!Character || !Controller || !ASC || Controller->GetPawn() != Character || IsUnavailable(Character)
		|| !ASC->AbilityActorInfo.IsValid() || ASC->AbilityActorInfo->AvatarActor.Get() != Character)
	{
		return Fail(Data, EMeleeAttackFailure::OwnerUnavailable);
	}
	if (Data.Phase == EMeleeAttackPhase::Execute && Data.Execution && Data.Execution->bEnded)
	{
		if (Data.Execution->bCancelled) { return Fail(Data, EMeleeAttackFailure::Cancelled); }
		Cleanup(Data);
		return EStateTreeRunStatus::Succeeded;
	}
	AActor* Target = Data.BoundTarget.Get();
	if (const UCombatTerritoryComponent* Territory = UCombatTerritoryComponent::Find(Character))
	{
		if (Territory->IsReturning() || (Data.Phase != EMeleeAttackPhase::Execute && Target && !Territory->AllowsTarget(Target)))
		{
			return Fail(Data, EMeleeAttackFailure::NoTarget);
		}
	}
	if ((!Target || IsUnavailable(Target)) && !(Data.bSkillDriven && Data.RequestedTarget.Mode == EAbilityTargetMode::NoExternalTarget))
	{
		return Fail(Data, EMeleeAttackFailure::NoTarget);
	}
	if (Data.TargetActor != Target || Data.AbilityId != Data.BoundAbilityId) { return Fail(Data, EMeleeAttackFailure::TargetChanged); }
	if (const ARPGAIController* RPGController = Cast<ARPGAIController>(Controller))
	{
		if (!Data.bSkillDriven && RPGController->CurrentEngagementTarget != Target)
		{
			return Fail(Data, RPGController->CurrentEngagementTarget ? EMeleeAttackFailure::TargetChanged : EMeleeAttackFailure::NoTarget);
		}
	}
	Data.Elapsed += FMath::Max(0.0f, DeltaTime);
	if (Data.bImmediate)
	{
		if (Data.Phase == EMeleeAttackPhase::Execute)
		{
			if (!Data.Execution || !Data.Execution->ActiveAbility.IsValid()) { return Fail(Data, EMeleeAttackFailure::Cancelled); }
			return Data.Elapsed >= Data.ExecutionTimeout ? Fail(Data, EMeleeAttackFailure::ExecutionTimeout) : EStateTreeRunStatus::Running;
		}
		FGameplayAbilitySpec* Ready = UE::IronicRPG::Melee::FindReadyAbility(*ASC, Data.AbilityId);
		return Ready ? StartPrepared(Data, Ready->Handle) : Fail(Data, EMeleeAttackFailure::AbilityUnavailable);
	}
	UMeleeContactSubsystem* Contacts = Character->GetWorld()->GetSubsystem<UMeleeContactSubsystem>();
	const bool bSuspended = Data.Phase == EMeleeAttackPhase::Approach && Character->GetCharacterMovement()->MovementMode == MOVE_None;
	if (bSuspended)
	{
		Contacts->End(Data.ContactHandle);
		Data.ContactHandle.Invalidate();
	}
	else
	{
		if (!Contacts->Refresh(Data.ContactHandle, Data.Phase == EMeleeAttackPhase::Execute))
		{
			Data.ContactHandle = Contacts->Begin(Character, Target, Data.EffectiveAttackRange);
			Contacts->Refresh(Data.ContactHandle, Data.Phase == EMeleeAttackPhase::Execute);
		}
	}
	UStrafeSlotSubsystem* Slots = Character->GetWorld()->GetSubsystem<UStrafeSlotSubsystem>();
	const float CapsuleRadius = Character->GetCapsuleComponent()->GetScaledCapsuleRadius();
	const float OccupancyRadius = CapsuleRadius + Data.SlotPadding;
	if (Data.Phase == EMeleeAttackPhase::Execute)
	{
		if (Data.SlotIndex != INDEX_NONE) { Slots->ReserveOccupied(Target, Character, Data.SlotIndex, CapsuleRadius); }
		if (!Data.Execution || !Data.Execution->ActiveAbility.IsValid()) { return Fail(Data, EMeleeAttackFailure::Cancelled); }
		return Data.Elapsed >= Data.ExecutionTimeout ? Fail(Data, EMeleeAttackFailure::ExecutionTimeout) : EStateTreeRunStatus::Running;
	}
	if (Data.Elapsed >= Data.ApproachTimeout) { return Fail(Data, EMeleeAttackFailure::ApproachTimeout); }
	FGameplayAbilitySpec* Spec = UE::IronicRPG::Melee::FindReadyAbility(*ASC, Data.AbilityId);
	if (!Spec) { return Fail(Data, EMeleeAttackFailure::AbilityUnavailable); }
	// A nonlethal movement lock pauses approach; an attack's own movement lock is allowed in Execute.
	if (Character->GetCharacterMovement()->MovementMode == MOVE_None) { StopMeleeMove(Data); return EStateTreeRunStatus::Running; }
	Data.MoveTimeRemaining -= DeltaTime;
	if (Data.MoveTask && Controller->GetPathFollowingComponent()->IsCurrentSegmentNavigationLink()) { return EStateTreeRunStatus::Running; }
	if (Data.MoveTimeRemaining > 0.0f) { return EStateTreeRunStatus::Running; }
	Data.MoveTimeRemaining = Data.MoveUpdateInterval;
	const FVector Offset = Character->GetActorLocation() - Target->GetActorLocation();
	const bool bInRange = Offset.Size2D() <= Data.EffectiveAttackRange;
	const float MinDistance = MinimumDistance(*Character, *Target, Data.SlotPadding);
	const float Radius = FMath::Max(MinDistance, Data.EffectiveAttackRange - 20.0f);
	const int32 Nearest = FMath::RoundToInt(FMath::Atan2(Offset.Y, Offset.X) * 8.0f / (2.0f * PI) + 8.0f) % 8;
	const auto TrySlot = [&](int32 Slot)
	{
		FVector Position;
		const bool bAtCurrentPosition = bInRange && Slot == Nearest;
		if (bAtCurrentPosition) { Position = Character->GetActorLocation(); }
		else if (!UE::IronicRPG::Strafe::ProjectCombatSlot(Character, *Controller, Target, Slot, Radius, MinDistance, Data.EffectiveAttackRange, Position))
		{
			return false;
		}
		if (!UCombatTerritoryComponent::CanMoveTo(Character, Position)) { return false; }
		const bool bClaimed = bAtCurrentPosition ? Slots->ReserveOccupied(Target, Character, Slot, CapsuleRadius)
			: Slots->Reserve(Target, Character, Slot, Position, OccupancyRadius);
		if (!bClaimed) { return false; }
		Data.SlotIndex = Slot;
		Data.Destination = Position;
		Slots->Release(Character, Slot);
		return true;
	};
	// Already standing in range takes precedence over a previously planned angular slot.
	bool bReserved = bInRange && TrySlot(Nearest);
	if (!bReserved && Data.SlotIndex != INDEX_NONE) { bReserved = TrySlot(Data.SlotIndex); }
	if (!bReserved && Data.PreferredSlotIndex != INDEX_NONE) { bReserved = TrySlot(Data.PreferredSlotIndex); }
	for (int32 Step = 0; !bReserved && Step < 8; ++Step)
	{
		const int32 Slot = (Nearest + (Step % 2 == 0 ? -(Step / 2) : (Step + 1) / 2) + 8) % 8;
		bReserved = TrySlot(Slot);
	}
	if (!bReserved)
	{
		StopMeleeMove(Data);
		if (!bInRange && !FNavigationSystem::GetCurrent<UNavigationSystemV1>(Character->GetWorld()))
		{
			return Fail(Data, EMeleeAttackFailure::NavigationUnavailable);
		}
		return EStateTreeRunStatus::Running;
	}
	const FVector Forward = Character->GetActorForwardVector().GetSafeNormal2D();
	const FVector TowardTarget = (-Offset).GetSafeNormal2D();
	const bool bFacing = FVector::DotProduct(Forward, TowardTarget) >= FMath::Cos(FMath::DegreesToRadians(Data.FacingTolerance));
	const bool bAtAttackPosition = bInRange && Data.SlotIndex == Nearest;
	if (bAtAttackPosition && bFacing && HasAttackLine(*Character, *Target))
	{
		return StartPrepared(Data, Spec->Handle);
	}
	if (bAtAttackPosition && HasAttackLine(*Character, *Target)) { StopMeleeMove(Data); return EStateTreeRunStatus::Running; }
	UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(Character->GetWorld());
	if (!Nav) { return Fail(Data, EMeleeAttackFailure::NavigationUnavailable); }
	const UCapsuleComponent* Capsule = Character->GetCapsuleComponent();
	const auto ProjectGoal = [&](const FVector& Requested, FVector& Out)
	{
		FNavLocation Projected;
		if (!Nav->ProjectPointToNavigation(Requested, Projected, FVector(40, 40, 200), &Character->GetNavAgentPropertiesRef())) { return false; }
		Out = Projected.Location + FVector(0, 0, Capsule->GetScaledCapsuleHalfHeight());
		return UCombatTerritoryComponent::CanMoveTo(Character, Out);
	};
	const bool bLocal = Offset.Size2D() <= Data.EffectiveAttackRange + 100.0f;
	if (bLocal)
	{
		const float Travel = Data.ApproachSpeed * FMath::Max(0.4f, Data.MoveUpdateInterval * 2.0f);
		const FVector Preferred = UE::IronicRPG::Strafe::Step(Character->GetActorLocation(), Target->GetActorLocation(), Data.SlotIndex,
			MinDistance, Data.EffectiveAttackRange - 10.0f, Travel);
		FVector Goal;
		if (!UE::IronicRPG::Strafe::FindLocalGoal(*Character, *Target, UCombatTerritoryComponent::LimitGoal(Character, Preferred),
			MinDistance, Travel, Data.SlotPadding, ProjectGoal, Goal))
		{
			StopMeleeMove(Data);
			return EStateTreeRunStatus::Running;
		}
		Data.Destination = Goal;
	}
	else
	{
		Slots->ReleaseLocalGoal(Character);
		Data.Destination.Z += Capsule->GetScaledCapsuleHalfHeight();
	}
	if (Data.MoveTask && Data.MoveTask->GetState() == EGameplayTaskState::Finished) { Data.MoveTask = nullptr; }
	if (Data.MoveTask && Data.MoveTask->GetMoveRequestRef().IsUsingPathfinding() == !bLocal
		&& FVector::DistSquared2D(Data.Destination, Data.MoveTask->GetMoveRequestRef().GetDestination()) < FMath::Square(15.0f)
		&& UCombatTerritoryComponent::CanMoveTo(Character, Data.MoveTask->GetMoveRequestRef().GetDestination())
		&& (!bLocal || Slots->ReserveLocalGoal(Character, Data.MoveTask->GetMoveRequestRef().GetDestination(),
			Capsule->GetScaledCapsuleRadius() + Data.SlotPadding * 0.5f)))
	{
		Data.Destination = Data.MoveTask->GetMoveRequestRef().GetDestination();
		return EStateTreeRunStatus::Running;
	}
	FAIMoveRequest Request;
	Request.SetGoalLocation(Data.Destination);
	Request.SetAcceptanceRadius(8.0f).SetUsePathfinding(!bLocal).SetAllowPartialPath(false).SetCanStrafe(true);
	Request.SetProjectGoalLocation(false).SetReachTestIncludesAgentRadius(false).SetReachTestIncludesGoalRadius(false);
	Request.SetNavigationFilter(Controller->GetDefaultNavigationFilterClass());
	if (!Data.MoveTask) { Data.MoveTask = UAITask::NewAITask<UAITask_MoveTo>(*Controller, *Controller, EAITaskPriority::High); }
	if (!Data.MoveTask) { return Fail(Data, EMeleeAttackFailure::NavigationUnavailable); }
	Data.MoveTask->SetUp(Controller, Request);
	if (Data.MoveTask->IsActive()) { Data.MoveTask->ConditionalPerformMove(); }
	else { Data.MoveTask->ReadyForActivation(); }
	return EStateTreeRunStatus::Running;
}

EStateTreeRunStatus FPreparationAccess::StartPrepared(FInstanceDataType& Data, FGameplayAbilitySpecHandle Handle)
{
	ACharacter* Character = Data.BoundCharacter.Get();
	URPGAbilitySystemComponent* ASC = Data.BoundASC.Get();
	AActor* Target = Data.BoundTarget.Get();
	if (Data.AttackToken.IsValid())
	{
		UCombatComponent* Combat = Data.BoundCombat.Get();
		if (!Combat || !Combat->BindAttackTokenToAbility(Data.AttackToken, *ASC, Handle))
		{
			return Fail(Data, EMeleeAttackFailure::ActivationFailed);
		}
	}
	StopMeleeMove(Data);
	if (!Data.bImmediate && FMath::IsNearlyEqual(Character->GetCharacterMovement()->MaxWalkSpeed, Data.ApproachSpeed))
	{
		Character->GetCharacterMovement()->MaxWalkSpeed = Data.PreviousSpeed;
	}
	Data.Phase = EMeleeAttackPhase::Execute;
	Data.Elapsed = 0.0f;
	Data.Execution = MakeShared<FMeleeAbilityExecution>();
	if (!Data.Execution->Start(*ASC, Data.AbilityId, Handle, Data.bSkillDriven ? &Data.RequestedTarget : nullptr))
	{
		return Fail(Data, EMeleeAttackFailure::ActivationFailed);
	}
	if (!Data.Execution->bEnded)
	{
		const auto* Active = Cast<URPGGameplayAbility>(Data.Execution->ActiveAbility.Get());
		if (!Data.bSkillDriven && Active && Active->GetAbilityAsset() && Active->GetAbilityAsset()->GetTargetingProfile() && Active->GetActionTarget() != Target)
		{
			return Fail(Data, EMeleeAttackFailure::TargetChanged);
		}
	}
	return Update(Data, 0.0f);
}

}
