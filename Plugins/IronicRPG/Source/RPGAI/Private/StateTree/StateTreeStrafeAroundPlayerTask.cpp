// Copyright Ironic Studio. All Rights Reserved.
#include "StateTree/StateTreeStrafeAroundPlayerTask.h"
#include "AI/CombatTerritoryComponent.h"

#include "AIController.h"
#include "Controllers/RPGAIController.h"
#include "Characters/CombatActorValidation.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "DrawDebugHelpers.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "NavigationSystem.h"
#include "NavigationPath.h"
#include "StateTreeExecutionContext.h"
#include "StateTree/StrafeGeometry.h"
#include "StateTree/CombatSlotNavigation.h"
#include "StateTree/PositioningPhase.h"
#include "StateTree/StrafeLocalSteering.h"
#include "StateTree/StrafeSlotSubsystem.h"
#include "StateTree/MeleeContactSubsystem.h"
#include "Tasks/AITask_MoveTo.h"

namespace
{
	void StopStrafeMove(FStateTreeStrafeAroundPlayerInstanceData& Data)
	{
		if (Data.MoveTask && Data.MoveTask->GetState() != EGameplayTaskState::Finished) { Data.MoveTask->ExternalCancel(); }
		Data.MoveTask = nullptr;
		if (ACharacter* Character = Data.BoundCharacter.Get())
		{
			Character->GetWorld()->GetSubsystem<UStrafeSlotSubsystem>()->ReleaseLocalGoal(Character);
		}
	}

	float NextSlotTime(const FStateTreeStrafeAroundPlayerInstanceData& Data)
	{
		return FMath::FRandRange(Data.MinSlotChangeTime, Data.MaxSlotChangeTime);
	}

	void UpdateCorrection(FStateTreeStrafeAroundPlayerInstanceData& Data)
	{
		if (Data.Phase != ECombatPositioningPhase::Strafe || Data.SlotIndex == INDEX_NONE)
		{
			Data.bCorrectAngle = false;
			Data.bCorrectDistance = false;
			return;
		}
		const FVector Offset = Data.BoundCharacter->GetActorLocation() - Data.BoundTarget->GetActorLocation();
		const float AngleError = FMath::Abs(FMath::FindDeltaAngleRadians(FMath::Atan2(Offset.Y, Offset.X), 2.0f * PI * Data.SlotIndex / 8.0f));
		UE::IronicRPG::Strafe::UpdateCorrection(Data.bCorrectAngle, Data.bCorrectDistance, Offset.Size2D(), FMath::RadiansToDegrees(AngleError),
			Data.MinTargetDistance, Data.MaxTargetDistance, Data.AngleCorrectionStart, Data.AngleCorrectionStop,
			Data.DistanceCorrectionInset, Data.SourceSlot != INDEX_NONE);
	}

	bool ProjectSlot(FStateTreeStrafeAroundPlayerInstanceData& Data, int32 Slot, FVector& Out)
	{
		return UE::IronicRPG::Strafe::ProjectCombatSlot(Data.BoundCharacter.Get(), *Data.BoundController, Data.BoundTarget.Get(), Slot,
			(Data.MinTargetDistance + Data.MaxTargetDistance) * 0.5f, Data.MinTargetDistance, Data.MaxTargetDistance, Out);
	}

	bool ReserveSlot(FStateTreeStrafeAroundPlayerInstanceData& Data, int32 Slot)
	{
		FVector Position;
		if (!ProjectSlot(Data, Slot, Position)) { return false; }
		ACharacter* Character = Data.BoundCharacter.Get();
		return Character->GetWorld()->GetSubsystem<UStrafeSlotSubsystem>()->Reserve(Data.BoundTarget.Get(), Character, Slot, Position,
			Character->GetCapsuleComponent()->GetScaledCapsuleRadius() + Data.SlotPadding);
	}
}

FStateTreeStrafeAroundPlayerTask::FStateTreeStrafeAroundPlayerTask()
{
	bShouldStateChangeOnReselect = false;
	bShouldCopyBoundPropertiesOnExitState = false;
}

void FStateTreeStrafeAroundPlayerTask::Cleanup(FInstanceDataType& Data)
{
	StopStrafeMove(Data);
	if (ACharacter* Character = Data.BoundCharacter.Get())
	{
		if (UStrafeSlotSubsystem* Slots = Character->GetWorld()->GetSubsystem<UStrafeSlotSubsystem>()) { Slots->Release(Character); }
		if (Data.bConfigured)
		{
			UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
			if (FMath::IsNearlyEqual(Movement->MaxWalkSpeed, Data.AppliedSpeed)) { Movement->MaxWalkSpeed = Data.PreviousSpeed; }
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
	Data.bCorrectAngle = false;
	Data.bCorrectDistance = false;
	Data.bConfigured = false;
	Data.bMeleeContactActive = false;
	Data.bMeleeContactHolding = false;
	Data.BoundCharacter.Reset();
	Data.BoundController.Reset();
	Data.BoundTarget.Reset();
	Data.SlotIndex = INDEX_NONE;
	Data.SourceSlot = INDEX_NONE;
}

EStateTreeRunStatus FStateTreeStrafeAroundPlayerTask::EnterState(
	FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	FInstanceDataType& Data = Context.GetInstanceData(*this);
	Cleanup(Data);
	ACharacter* Character = IsValid(Data.AIController) ? Cast<ACharacter>(Data.AIController->GetPawn()) : nullptr;
	const bool bValid = FMath::IsFinite(Data.ApproachSpeed) && Data.ApproachSpeed > 0.0f
		&& FMath::IsFinite(Data.PositioningEnterDistance) && FMath::IsFinite(Data.PositioningExitDistance)
		&& FMath::IsFinite(Data.StrafeEnterDistance) && FMath::IsFinite(Data.StrafeExitDistance)
		&& Data.StrafeEnterDistance >= Data.MaxTargetDistance && Data.StrafeExitDistance > Data.StrafeEnterDistance
		&& Data.PositioningEnterDistance >= Data.StrafeExitDistance && Data.PositioningExitDistance > Data.PositioningEnterDistance
		&& FMath::IsFinite(Data.StrafeSpeed) && FMath::IsFinite(Data.MinTargetDistance) && FMath::IsFinite(Data.MaxTargetDistance)
		&& FMath::IsFinite(Data.MinSlotChangeTime) && FMath::IsFinite(Data.MaxSlotChangeTime) && FMath::IsFinite(Data.MoveUpdateInterval)
		&& FMath::IsFinite(Data.AngleCorrectionStart) && FMath::IsFinite(Data.AngleCorrectionStop)
		&& Data.AngleCorrectionStop >= 0.0f && Data.AngleCorrectionStart > Data.AngleCorrectionStop && Data.AngleCorrectionStart <= 22.5f
		&& FMath::IsFinite(Data.DistanceCorrectionInset) && Data.DistanceCorrectionInset >= 0.0f
		&& FMath::IsFinite(Data.SlotPadding) && Data.StrafeSpeed > 0.0f && Data.MinTargetDistance > 0.0f
		&& Data.MaxTargetDistance >= Data.MinTargetDistance && Data.MinSlotChangeTime >= 0.1f
		&& Data.MaxSlotChangeTime >= Data.MinSlotChangeTime && Data.MoveUpdateInterval >= 0.05f && Data.SlotPadding >= 0.0f
		&& Data.MeleeContact.IsValid();
	if (!Character || !Character->HasAuthority() || !UE::IronicRPG::Combat::IsActorAvailable(Data.TargetActor) || Data.TargetActor == Character || !bValid
		|| !FNavigationSystem::GetCurrent<UNavigationSystemV1>(Character->GetWorld()))
	{
		UE_LOG(LogTemp, Display, TEXT("Strafe Around Player requires valid distances/timers, a target, an authoritative Character and navigation."));
		return EStateTreeRunStatus::Failed;
	}
	Data.BoundCharacter = Character;
	Data.BoundController = Data.AIController;
	Data.BoundTarget = Data.TargetActor;
	UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
	Data.PreviousSpeed = Movement->MaxWalkSpeed;
	Data.Phase = UE::IronicRPG::Strafe::SelectPhase(ECombatPositioningPhase::Chase,
		FVector::Dist2D(Character->GetActorLocation(), Data.TargetActor->GetActorLocation()), Data.PositioningEnterDistance,
		Data.PositioningExitDistance, Data.StrafeEnterDistance, Data.StrafeExitDistance);
	Data.AppliedSpeed = Data.Phase == ECombatPositioningPhase::Strafe ? Data.StrafeSpeed : Data.ApproachSpeed;
	Data.bPreviousOrientToMovement = Movement->bOrientRotationToMovement;
	Data.bPreviousControllerRotation = Movement->bUseControllerDesiredRotation;
	Data.PreviousFocus = Data.AIController->GetFocusActorForPriority(EAIFocusPriority::Gameplay);
	Data.PreviousFocalPoint = Data.AIController->GetFocalPointForPriority(EAIFocusPriority::Gameplay);
	Movement->MaxWalkSpeed = Data.AppliedSpeed;
	Movement->bOrientRotationToMovement = false;
	Movement->bUseControllerDesiredRotation = true;
	Data.AIController->SetFocus(Data.TargetActor);
	Data.bConfigured = true;
	Data.SlotTimeRemaining = NextSlotTime(Data);
	Data.MoveTimeRemaining = 0.0f;
	Data.BlockedTime = 0.0f;
	return Update(Data, 0.0f);
}

EStateTreeRunStatus FStateTreeStrafeAroundPlayerTask::Update(FInstanceDataType& Data, float DeltaTime)
{
	ACharacter* Character = Data.BoundCharacter.Get();
	AAIController* Controller = Data.BoundController.Get();
	AActor* Target = Data.BoundTarget.Get();
	const ARPGAIController* RPGController = Cast<ARPGAIController>(Controller);
	if (!UE::IronicRPG::Combat::IsActorAvailable(Character) || !Controller || !UE::IronicRPG::Combat::IsActorAvailable(Target)
		|| Controller->GetPawn() != Character || Data.TargetActor != Target || (RPGController && RPGController->CurrentEngagementTarget != Target))
	{
		Cleanup(Data);
		return EStateTreeRunStatus::Failed;
	}
	UStrafeSlotSubsystem* Slots = Character->GetWorld()->GetSubsystem<UStrafeSlotSubsystem>();
	const bool bOnNavigationLink = Data.MoveTask && Controller->GetPathFollowingComponent()->IsCurrentSegmentNavigationLink();
	const FMeleeContactConstraint Contact = bOnNavigationLink ? FMeleeContactConstraint()
		: Character->GetWorld()->GetSubsystem<UMeleeContactSubsystem>()->Query(Character, Data.MeleeContact);
	const bool bContactChanged = Data.bMeleeContactActive != Contact.bActive || Data.bMeleeContactHolding != (Contact.bActive && Contact.bHolding);
	Data.bMeleeContactActive = Contact.bActive;
	Data.bMeleeContactHolding = Contact.bActive && Contact.bHolding;
	if (bContactChanged && !bOnNavigationLink)
	{
		StopStrafeMove(Data);
		Data.MoveTimeRemaining = 0.0f;
	}
	if (Contact.bActive && Data.SourceSlot != INDEX_NONE)
	{
		// A transitional source claim at the defender must not exclude a valid short-range attacker.
		Slots->Release(Character, Data.SlotIndex);
		Data.SourceSlot = INDEX_NONE;
	}
	const float Radius = (Data.MinTargetDistance + Data.MaxTargetDistance) * 0.5f;
	const float OccupancyRadius = Character->GetCapsuleComponent()->GetScaledCapsuleRadius() + Data.SlotPadding;
	// Refresh logical reservations without repeating path searches every frame.
	if (Data.SlotIndex != INDEX_NONE && !Slots->Reserve(Target, Character, Data.SlotIndex,
		Target->GetActorLocation() + UE::IronicRPG::Strafe::SlotDirection(Data.SlotIndex) * Radius, OccupancyRadius))
	{
		Slots->Release(Character);
		Data.SlotIndex = INDEX_NONE;
		Data.SourceSlot = INDEX_NONE;
		StopStrafeMove(Data);
	}
	if (Data.SourceSlot != INDEX_NONE)
	{
		Slots->Reserve(Target, Character, Data.SourceSlot, Character->GetActorLocation(), OccupancyRadius);
	}
	// Temporary ability movement locks suspend this action without completing its StateTree state.
	if (Character->GetCharacterMovement()->MovementMode == MOVE_None)
	{
		StopStrafeMove(Data);
		Data.MoveTimeRemaining = 0.0f;
		Data.BlockedTime = 0.0f;
		return EStateTreeRunStatus::Running;
	}
	if (Contact.bActive && Contact.bHolding)
	{
		StopStrafeMove(Data);
		Data.Destination = Character->GetActorLocation();
		Data.MoveTimeRemaining = 0.0f;
		Data.BlockedTime = 0.0f;
		return EStateTreeRunStatus::Running;
	}
	const float TargetDistance = FVector::Dist2D(Character->GetActorLocation(), Target->GetActorLocation());
	const bool bOnLink = Data.MoveTask && Controller->GetPathFollowingComponent()->IsCurrentSegmentNavigationLink();
	const ECombatPositioningPhase NextPhase = bOnLink ? Data.Phase : UE::IronicRPG::Strafe::SelectPhase(Data.Phase, TargetDistance,
		Data.PositioningEnterDistance, Data.PositioningExitDistance, Data.StrafeEnterDistance, Data.StrafeExitDistance);
	if (NextPhase != Data.Phase)
	{
		if (NextPhase == ECombatPositioningPhase::Chase)
		{
			Character->GetWorld()->GetSubsystem<UStrafeSlotSubsystem>()->Release(Character);
			Data.SlotIndex = INDEX_NONE;
			Data.SourceSlot = INDEX_NONE;
		}
		Data.Phase = NextPhase;
		Data.MoveTimeRemaining = 0.0f;
	}
	UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
	const float PhaseSpeed = Data.Phase == ECombatPositioningPhase::Strafe ? Data.StrafeSpeed : Data.ApproachSpeed;
	const float DesiredSpeed = Contact.bRecovering ? FMath::Min(PhaseSpeed, Data.MeleeContact.RecoverySpeed) : PhaseSpeed;
	if (FMath::IsNearlyEqual(Movement->MaxWalkSpeed, Data.AppliedSpeed))
	{
		Data.AppliedSpeed = DesiredSpeed;
		Movement->MaxWalkSpeed = DesiredSpeed;
	}
	Data.MoveTimeRemaining -= DeltaTime;
	UpdateCorrection(Data);
	if (Data.Phase == ECombatPositioningPhase::Strafe && Data.SlotIndex != INDEX_NONE && Data.SourceSlot == INDEX_NONE
		&& !Data.bCorrectAngle && !Data.bCorrectDistance) { Data.SlotTimeRemaining -= DeltaTime; }
	if (Data.MoveTask && Controller->GetPathFollowingComponent()->IsCurrentSegmentNavigationLink()) { return EStateTreeRunStatus::Running; }
	if (Data.MoveTimeRemaining > 0.0f) { return EStateTreeRunStatus::Running; }
	Data.MoveTimeRemaining = Data.MoveUpdateInterval;
	if (Data.bDrawDebug)
	{
		for (int32 Slot = 0; Slot < 8; ++Slot)
		{
			const FVector Point = Target->GetActorLocation() + UE::IronicRPG::Strafe::SlotDirection(Slot) * Radius;
			DrawDebugSphere(Character->GetWorld(), Point, 15.0f, 8, Slot == Data.SlotIndex ? FColor::Green : FColor::Silver,
				false, Data.MoveUpdateInterval * 2.0f);
		}
		for (float Limit : { Data.MinTargetDistance, Data.MaxTargetDistance })
		{
			DrawDebugCircle(Character->GetWorld(), Target->GetActorLocation(), Limit, 32, FColor::Yellow, false,
				Data.MoveUpdateInterval * 2.0f, 0, 1.0f, FVector::ForwardVector, FVector::RightVector, false);
		}
	}
	if (Data.Phase != ECombatPositioningPhase::Chase && Data.SlotIndex == INDEX_NONE)
	{
		const FVector Offset = Character->GetActorLocation() - Target->GetActorLocation();
		const int32 Nearest = FMath::RoundToInt(FMath::Atan2(Offset.Y, Offset.X) * 8.0f / (2.0f * PI) + 8.0f) % 8;
		for (int32 Step = 0; Step < 8; ++Step)
		{
			const int32 Slot = (Nearest + (Step % 2 == 0 ? -(Step / 2) : (Step + 1) / 2) + 8) % 8;
			if (ReserveSlot(Data, Slot)) { Data.SlotIndex = Slot; break; }
		}
	}
	UpdateCorrection(Data);
	const FVector Offset = Character->GetActorLocation() - Target->GetActorLocation();
	const float Distance = Offset.Size2D();
	const float AngleError = FMath::Abs(FMath::FindDeltaAngleRadians(FMath::Atan2(Offset.Y, Offset.X), 2.0f * PI * Data.SlotIndex / 8.0f));
	const bool bAtSlot = Data.SlotIndex != INDEX_NONE && AngleError <= FMath::DegreesToRadians(Data.AngleCorrectionStop)
		&& Distance >= Data.MinTargetDistance && Distance <= Data.MaxTargetDistance;
	if (bAtSlot && Data.SourceSlot != INDEX_NONE) { Slots->Release(Character, Data.SlotIndex); Data.SourceSlot = INDEX_NONE; }
	if (!Contact.bActive && Data.Phase == ECombatPositioningPhase::Strafe && Data.SlotIndex != INDEX_NONE && Data.SourceSlot == INDEX_NONE
		&& !Data.bCorrectAngle && !Data.bCorrectDistance && Data.SlotTimeRemaining <= 0.0f)
	{
		const int32 Direction = FMath::RandBool() ? 1 : -1;
		for (int32 Sign : { Direction, -Direction })
		{
			const int32 Candidate = (Data.SlotIndex + Sign + 8) % 8;
			if (ReserveSlot(Data, Candidate)) { Data.SourceSlot = Data.SlotIndex; Data.SlotIndex = Candidate; break; }
		}
		Data.SlotTimeRemaining = NextSlotTime(Data);
	}
	const float Travel = Data.AppliedSpeed * FMath::Max(0.4f, Data.MoveUpdateInterval * 2.0f);
	UpdateCorrection(Data);
	const bool bHolding = Data.SlotIndex == INDEX_NONE || (Data.Phase == ECombatPositioningPhase::Strafe
		&& !Data.bCorrectAngle && !Data.bCorrectDistance && Data.SourceSlot == INDEX_NONE);
	const FVector PreferredGoal = bHolding ? Character->GetActorLocation() : UE::IronicRPG::Strafe::Step(Character->GetActorLocation(),
		Target->GetActorLocation(), Data.SlotIndex, Data.MinTargetDistance, Data.MaxTargetDistance, Travel, Data.bCorrectAngle, Data.bCorrectDistance);
	const FVector Goal = UCombatTerritoryComponent::LimitGoal(Character, Contact.LimitGoal(Character->GetActorLocation(), PreferredGoal));
	UNavigationSystemV1* Nav = FNavigationSystem::GetCurrent<UNavigationSystemV1>(Character->GetWorld());
	const UCapsuleComponent* Capsule = Character->GetCapsuleComponent();
	const auto ProjectGoal = [&](const FVector& Requested, FVector& Out)
	{
		FNavLocation Projected;
		if (!Nav || !Nav->ProjectPointToNavigation(Requested, Projected, FVector(40.0f, 40.0f, 200.0f), &Character->GetNavAgentPropertiesRef()))
		{
			return false;
		}
		Out = Projected.Location + FVector(0.0f, 0.0f, Capsule->GetScaledCapsuleHalfHeight());
		return UCombatTerritoryComponent::CanMoveTo(Character, Out);
	};
	const bool bChasing = Data.Phase == ECombatPositioningPhase::Chase;
	const bool bApproaching = !Contact.bActive && (bChasing || (Data.Phase == ECombatPositioningPhase::Approach && Data.SlotIndex != INDEX_NONE));
	if (bApproaching) { Slots->ReleaseLocalGoal(Character); }
	FVector LocalGoal;
	const ACharacter* TargetCharacter = Cast<ACharacter>(Target);
	const float CollisionDistance = Capsule->GetScaledCapsuleRadius() + Data.SlotPadding
		+ (TargetCharacter ? TargetCharacter->GetCapsuleComponent()->GetScaledCapsuleRadius() : 0.0f);
	const float LocalMinDistance = Contact.bActive ? CollisionDistance : Data.MinTargetDistance;
	const bool bBlocked = bApproaching
		? !ProjectGoal(UCombatTerritoryComponent::LimitGoal(Character, bChasing ? Target->GetActorLocation()
			: Target->GetActorLocation() + UE::IronicRPG::Strafe::SlotDirection(Data.SlotIndex) * Radius), LocalGoal)
		: !UE::IronicRPG::Strafe::FindLocalGoal(*Character, *Target, Goal, LocalMinDistance, Travel, Data.SlotPadding, ProjectGoal, LocalGoal,
			[&](const FVector& Candidate) { return Contact.AllowsGoal(Character->GetActorLocation(), Candidate)
				&& UCombatTerritoryComponent::CanMoveTo(Character, Candidate); });
	if (bBlocked)
	{
		StopStrafeMove(Data);
		Data.BlockedTime += Data.MoveUpdateInterval;
		if (Data.BlockedTime >= 2.0f) { Slots->Release(Character); Data.SlotIndex = INDEX_NONE; Data.SourceSlot = INDEX_NONE; Data.BlockedTime = 0.0f; }
		return EStateTreeRunStatus::Running;
	}
	Data.BlockedTime = 0.0f;
	Data.Destination = LocalGoal;
	Data.Destination.Z = Character->GetActorLocation().Z;
	if (FVector::DistSquared2D(Data.Destination, Character->GetActorLocation()) <= FMath::Square(8.0f))
	{
		StopStrafeMove(Data);
		return EStateTreeRunStatus::Running;
	}
	if (Data.MoveTask && Data.MoveTask->GetState() == EGameplayTaskState::Finished) { Data.MoveTask = nullptr; }
	if (Data.MoveTask && Data.MoveTask->GetMoveRequestRef().IsUsingPathfinding() == bApproaching
		&& Contact.AllowsGoal(Character->GetActorLocation(), Data.MoveTask->GetMoveRequestRef().GetDestination())
		&& UCombatTerritoryComponent::CanMoveTo(Character, Data.MoveTask->GetMoveRequestRef().GetDestination())
		&& FVector::DistSquared2D(Data.MoveTask->GetMoveRequestRef().GetDestination(), Data.Destination) < FMath::Square(15.0f)
		&& (bApproaching || Slots->ReserveLocalGoal(Character, Data.MoveTask->GetMoveRequestRef().GetDestination(),
			Capsule->GetScaledCapsuleRadius() + Data.SlotPadding * 0.5f)))
	{
		// Keep the claim on the actual request when its small update is throttled.
		Data.Destination = Data.MoveTask->GetMoveRequestRef().GetDestination();
		return EStateTreeRunStatus::Running;
	}
	FAIMoveRequest Request;
	Request.SetGoalLocation(Data.Destination);
	Request.SetAcceptanceRadius(8.0f).SetUsePathfinding(bApproaching).SetAllowPartialPath(false).SetCanStrafe(true);
	Request.SetProjectGoalLocation(false).SetReachTestIncludesAgentRadius(false).SetReachTestIncludesGoalRadius(false);
	Request.SetNavigationFilter(Controller->GetDefaultNavigationFilterClass());
	if (!Data.MoveTask) { Data.MoveTask = UAITask::NewAITask<UAITask_MoveTo>(*Controller, *Controller, EAITaskPriority::High); }
	if (!Data.MoveTask) { Cleanup(Data); return EStateTreeRunStatus::Failed; }
	Data.MoveTask->SetUp(Controller, Request);
	if (Data.MoveTask->IsActive()) { Data.MoveTask->ConditionalPerformMove(); }
	else { Data.MoveTask->ReadyForActivation(); }
	return EStateTreeRunStatus::Running;
}

EStateTreeRunStatus FStateTreeStrafeAroundPlayerTask::Tick(FStateTreeExecutionContext& Context, float DeltaTime) const
{
	return Update(Context.GetInstanceData(*this), DeltaTime);
}

void FStateTreeStrafeAroundPlayerTask::ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const
{
	Cleanup(Context.GetInstanceData(*this));
}
