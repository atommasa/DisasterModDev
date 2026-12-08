// Copyright Ironic Studio. All Rights Reserved.


#include "Characters/Components/RPGCharacterMovementComponent.h"
#include "Characters/BaseCharacter.h"

URPGCharacterMovementComponent::URPGCharacterMovementComponent()
{
	PrimaryComponentTick.bCanEverTick = true;

	RotationRate = FRotator(0.0f, 180.0f, 0.0f);
	bUseControllerDesiredRotation = false;
	bOrientRotationToMovement = true;

	GravityScale = 3.0f;

	JumpZVelocity = 1000.0f;
	AirControl = 0.5f;
	FallingLateralFriction = 2.0f;

	bRunPhysicsWithNoController = true;
}

void URPGCharacterMovementComponent::RequestDirectMove(const FVector& MoveVelocity, bool bForceMaxSpeed)
{
	if (HasPartySwitchMovement()) { return; }
	// Direct path following bypasses the pawn input vector, including airborne air-control requests.
	bHasDirectMovementInput = !MoveVelocity.IsNearlyZero();
	Super::RequestDirectMove(MoveVelocity, bForceMaxSpeed);
}

void URPGCharacterMovementComponent::RequestPathMove(const FVector& MoveInput)
{
	if (!HasPartySwitchMovement()) { Super::RequestPathMove(MoveInput); }
}

float URPGCharacterMovementComponent::GetMaxSpeed() const
{
	// The AI and player keep their own walk speeds while the switch drives movement.
	return HasPartySwitchMovement() && IsMovingOnGround() ? PartySwitchMoveSpeed : Super::GetMaxSpeed();
}

bool URPGCharacterMovementComponent::TryBeginPartySwitchMovement(UObject* Source, FGuid RequestId, float MoveSpeed)
{
	if (!IsValid(Source) || !RequestId.IsValid() || !FMath::IsFinite(MoveSpeed) || MoveSpeed <= 0.0f
		|| bEndingPlay || HasPartySwitchMovement() || !IsMovingOnGround())
	{
		return false;
	}
	PartySwitchMovementSource = Source;
	PartySwitchMovementId = RequestId;
	PartySwitchMoveSpeed = MoveSpeed;
	ConsumeInputVector();
	TargetDirection = FVector::ZeroVector;
	StopMovementImmediately();
	return true;
}

bool URPGCharacterMovementComponent::SetPartySwitchVelocity(const UObject* Source, FGuid RequestId, const FVector& MoveVelocity)
{
	if (bEndingPlay || PartySwitchMovementSource.Get() != Source || PartySwitchMovementId != RequestId || !IsMovingOnGround()) { return false; }
	TargetDirection = MoveVelocity.GetSafeNormal2D();
	bHasDirectMovementInput = !TargetDirection.IsNearlyZero();
	if (bHasDirectMovementInput) { Super::RequestDirectMove(MoveVelocity, false); }
	else { StopMovementImmediately(); }
	return true;
}

bool URPGCharacterMovementComponent::EndPartySwitchMovement(const UObject* Source, FGuid RequestId)
{
	if (PartySwitchMovementSource.Get(true) != Source || PartySwitchMovementId != RequestId) { return false; }
	PartySwitchMovementSource.Reset();
	PartySwitchMovementId.Invalidate();
	PartySwitchMoveSpeed = 0.0f;
	TargetDirection = FVector::ZeroVector;
	StopActiveMovement();
	if (IsMovingOnGround() && !HasAnimRootMotion() && !HasRootMotionSources()) { StopMovementImmediately(); }
	return true;
}

bool URPGCharacterMovementComponent::ShouldComputeAccelerationToReachRequestedVelocity(float RequestedSpeed) const
{
	return !HasPartySwitchMovement() && Super::ShouldComputeAccelerationToReachRequestedVelocity(RequestedSpeed);
}

void URPGCharacterMovementComponent::StopActiveMovement()
{
	bHasDirectMovementInput = false;
	Super::StopActiveMovement();
}

void URPGCharacterMovementComponent::SetMovementMode(EMovementMode NewMovementMode, uint8 NewCustomMode)
{
	if (!CastingMovementLocks.IsEmpty())
	{
		// Even an explicit MOVE_None request must survive the final casting release.
		MovementModeWithoutCasting = NewMovementMode;
		CustomMovementModeWithoutCasting = NewMovementMode == MOVE_Custom ? NewCustomMode : 0;
		if (NewMovementMode != MOVE_Walking && NewMovementMode != MOVE_NavWalking) { FinishActionApproach(EAbilityApproachResult::OwnershipLost); }
		Super::SetMovementMode(MOVE_None);
		return;
	}

	Super::SetMovementMode(NewMovementMode, NewCustomMode);
}

bool URPGCharacterMovementComponent::AcquireCastingMovementLock(UObject* Source, FGuid& OutHandle)
{
	if (!IsValid(Source) || OutHandle.IsValid() || bEndingPlay || !IsValid(GetOwner()) || GetOwner()->IsActorBeingDestroyed())
	{
		return false;
	}

	if (CastingMovementLocks.IsEmpty())
	{
		MovementModeWithoutCasting = MovementMode;
		CustomMovementModeWithoutCasting = CustomMovementMode;
	}

	OutHandle = FGuid::NewGuid();
	FinishActionApproach(EAbilityApproachResult::OwnershipLost);
	CastingMovementLocks.Add(OutHandle, Source);
	// Bypass the external-request path so the temporary restriction never becomes the restore mode.
	Super::SetMovementMode(MOVE_None);
	return true;
}

bool URPGCharacterMovementComponent::ReleaseCastingMovementLock(const UObject* Source, FGuid Handle)
{
	const TWeakObjectPtr<UObject>* LockSource = CastingMovementLocks.Find(Handle);
	if (!LockSource || LockSource->Get() != Source)
	{
		return false;
	}

	if (Handle == ApproachCastingHandle) { FinishActionApproach(EAbilityApproachResult::OwnershipLost); }
	CastingMovementLocks.Remove(Handle);
	if (CastingMovementLocks.IsEmpty() && !bEndingPlay && IsValid(GetOwner()) && !GetOwner()->IsActorBeingDestroyed())
	{
		// Retire the old snapshot before callbacks can acquire a new lock.
		const EMovementMode RestoreMode = MovementModeWithoutCasting;
		const uint8 RestoreCustomMode = CustomMovementModeWithoutCasting;
		MovementModeWithoutCasting = MOVE_None;
		CustomMovementModeWithoutCasting = 0;
		Super::SetMovementMode(RestoreMode, RestoreCustomMode);
	}

	return true;
}

void URPGCharacterMovementComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	// Teardown must not restore movement or run acquisition callbacks on an ending actor.
	bEndingPlay = true;
	FinishActionApproach(EAbilityApproachResult::OwnershipLost);
	CastingMovementLocks.Reset();
	PartySwitchMovementSource.Reset();
	PartySwitchMovementId.Invalidate();
	PartySwitchMoveSpeed = 0.0f;
	Super::EndPlay(EndPlayReason);
}

void URPGCharacterMovementComponent::InitializeComponent()
{
	Super::InitializeComponent();

	// Set the RPGCharacterOwner to the owner of this component
	RPGCharacterOwner = Cast<ABaseCharacter>(GetOwner());

	MaxWalkSpeedBeforeSprint = MaxWalkSpeed;
}

void URPGCharacterMovementComponent::UpdateCharacterStateBeforeMovement(float DeltaSeconds)
{
	if (!RPGCharacterOwner->IsAIControlled())
	{
		SmoothRotateToTargetDirection(DeltaSeconds);
		UpdateJumpRotateGraceTime(DeltaSeconds);
	}

	Super::UpdateCharacterStateBeforeMovement(DeltaSeconds);
}

void URPGCharacterMovementComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	// Sample before Super consumes input. Both player input and acceleration-based AI paths use this vector.
	const bool bInputThisTick = !GetPendingInputVector().IsNearlyZero() || bHasDirectMovementInput;
	bHasDirectMovementInput = false;
	if (!bEndingPlay && HasValidData() && !ShouldSkipUpdate(DeltaTime) && CharacterOwner->GetLocalRole() != ROLE_SimulatedProxy)
	{
		if (bHasMovementInput != bInputThisTick)
		{
			bHasMovementInput = bInputThisTick;
			if (bHasMovementInput) { OnMovementInputStarted.Broadcast(); }
			else { OnMovementInputStopped.Broadcast(); }
		}
	}

	// MOVE_None may discard root motion in Super; reject competing motion before it is consumed.
	if ((CharacterOwner && CharacterOwner->IsPlayingRootMotion()) || HasRootMotionSources())
	{
		FinishActionApproach(EAbilityApproachResult::Unsupported);
	}
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);
	TickActionApproach(DeltaTime);
}

void URPGCharacterMovementComponent::CharacterMove(const FVector& Direction, float Scale)
{
	if (!RPGCharacterOwner || HasPartySwitchMovement() || Scale == 0.0f || Direction.IsNearlyZero())
	{
		return;
	}

	// Normalized direction to avoid scaling issues
	FVector NormalizedDir = Direction.GetSafeNormal();

	TargetDirection = (NormalizedDir * Scale).GetSafeNormal();

	// Add input vector scaled by the normalized direction and scale factor
	AddInputVector(NormalizedDir * Scale);
}

void URPGCharacterMovementComponent::CharacterJump()
{
	if (!RPGCharacterOwner || IsFalling())
	{
		return;
	}

	// Set remaining grace time for jump rotation
	JumpRotateGraceTimeRemaining = JumpRotateGraceDuration;

	// Trigger the jump action on the RPGCharacterOwner
	RPGCharacterOwner->Jump();
}

void URPGCharacterMovementComponent::CharacterSprint()
{
	if (!RPGCharacterOwner || IsFalling())
	{
		return;
	}

	if (IsWalking())
	{
		MaxWalkSpeed = MaxSprintSpeed;
	}
}

void URPGCharacterMovementComponent::CharacterDash()
{
	if (!RPGCharacterOwner || IsFalling())
	{
		return;
	}
	
	FRotator CharacterRotation = RPGCharacterOwner->GetActorRotation();
	FVector DashDirection = CharacterRotation.Vector().GetSafeNormal();
	if (!DashDirection.IsNearlyZero())
	{
		FVector DashVelocity = DashDirection * DashSpeed;
		RPGCharacterOwner->LaunchCharacter(DashVelocity, true, true);
		DashCount--;
	}
}

void URPGCharacterMovementComponent::SmoothRotateToTargetDirection(float DeltaTime)
{
	if (!RPGCharacterOwner || TargetDirection.IsNearlyZero())
	{
		return;
	}

	// Check if the character is falling and if the grace time has expired
	if (IsFalling() && JumpRotateGraceTimeRemaining <= 0.0f)
	{
		return;
	}

	// Calculate the desired rotation based on the target direction
	FRotator DesiredRotation = TargetDirection.Rotation();

	// Smoothly interpolate the character's rotation towards the desired rotation
	FRotator CurrentRotation = RPGCharacterOwner->GetActorRotation();
	FRotator NewRotation = FMath::RInterpTo(CurrentRotation, DesiredRotation, DeltaTime, 10.0f);

	RPGCharacterOwner->SetActorRotation(NewRotation);
}

void URPGCharacterMovementComponent::UpdateJumpRotateGraceTime(float DeltaTime)
{
	if (JumpRotateGraceTimeRemaining > 0.0f)
	{
		JumpRotateGraceTimeRemaining -= DeltaTime;
	}
}

void URPGCharacterMovementComponent::ResetToWalkingSpeed()
{
	if (!RPGCharacterOwner)
	{
		return;
	}

	// Reset the max walk speed to the original value
	MaxWalkSpeed = MaxWalkSpeedBeforeSprint;
}
