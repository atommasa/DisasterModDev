// Copyright Ironic Studio. All Rights Reserved.
#include "Characters/Components/RPGCharacterMovementComponent.h"
#include "Characters/CombatActorValidation.h"
#include "Targeting/CombatTargetingLibrary.h"
#include "Targeting/CombatTargetingProfile.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "GameFramework/Character.h"
#include "GameFramework/Controller.h"
#include "Engine/ScopedMovementUpdate.h"
#include "Abilities/GameplayAbility.h"
#include "Abilities/RPGGameplayAbility.h"

bool FAbilityApproachAssistSettings::IsConfigurationValid() const
{
	return FMath::IsFinite(DesiredSurfaceGap) && DesiredSurfaceGap >= 10.0f
		&& FMath::IsFinite(MaxTravelDistance) && MaxTravelDistance > 0.0f
		&& FMath::IsFinite(MaxSpeed) && MaxSpeed > 0.0f
		&& FMath::IsFinite(MaxDuration) && MaxDuration > 0.0f
		&& FMath::IsFinite(MaxSpeed * MaxDuration)
		&& FMath::IsFinite(MaxStartAngle) && MaxStartAngle >= 0.0f && MaxStartAngle <= 180.0f
		&& FMath::IsFinite(TargetDriftLimit) && TargetDriftLimit >= 0.0f
		&& FMath::IsFinite(ArrivalTolerance) && ArrivalTolerance >= 0.0f && ArrivalTolerance <= DesiredSurfaceGap;
}

bool URPGCharacterMovementComponent::HasActionApproachAuthority() const
{
	const auto* Source = CastingMovementLocks.Find(ApproachCastingHandle);
	const UGameplayAbility* Ability = Cast<UGameplayAbility>(ApproachSource.Get());
	return !bEndingPlay && IsActive() && IsComponentTickEnabled() && HasValidData() && CharacterOwner->HasAuthority()
		&& Ability && Ability->IsActive() && Ability->GetAvatarActorFromActorInfo() == CharacterOwner
		&& CharacterOwner->GetController() && CharacterOwner->GetController()->IsPlayerController()
		&& CharacterOwner->GetController() == ApproachController.Get()
		&& CastingMovementLocks.Num() == 1 && Source && Source->IsValid() && Source->Get() == ApproachSource.Get()
		&& MovementMode == MOVE_None && (MovementModeWithoutCasting == MOVE_Walking || MovementModeWithoutCasting == MOVE_NavWalking)
		&& UpdatedComponent == CharacterOwner->GetCapsuleComponent() && UpdatedComponent->IsQueryCollisionEnabled()
		&& !UpdatedComponent->IsSimulatingPhysics() && !CharacterOwner->IsPlayingRootMotion() && !HasRootMotionSources()
		&& UE::IronicRPG::Combat::IsActorAvailable(CharacterOwner);
}

bool URPGCharacterMovementComponent::CheckApproachGround(const FVector& Position, FVector& GroundedPosition) const
{
	FFindFloorResult Floor;
	FindFloor(Position, Floor, false);
	if (!Floor.IsWalkableFloor() || Floor.HitResult.bStartPenetrating || Floor.GetDistanceToFloor() < -0.1f
		|| Floor.GetDistanceToFloor() > 8.0f) { return false; }
	FHitResult CenterFloor;
	FCollisionQueryParams Params(SCENE_QUERY_STAT(ApproachGround), false, CharacterOwner);
	const float HalfHeight = CharacterOwner->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	const FCollisionResponseParams Responses(UpdatedComponent->GetCollisionResponseToChannels());
	if (!GetWorld()->LineTraceSingleByChannel(CenterFloor, Position, Position - FVector(0, 0, HalfHeight + 8.0f),
		UpdatedComponent->GetCollisionObjectType(), Params, Responses) || !IsWalkable(CenterFloor)
		|| CenterFloor.ImpactNormal.Z < FMath::Cos(FMath::DegreesToRadians(15.0f))
		|| !CenterFloor.GetComponent() || CenterFloor.GetComponent()->Mobility == EComponentMobility::Movable
		|| Cast<APawn>(CenterFloor.GetActor())) { return false; }
	GroundedPosition = FVector(Position.X, Position.Y, CenterFloor.ImpactPoint.Z + HalfHeight + 2.0f);
	return FMath::Abs(GroundedPosition.Z - Position.Z) <= 6.0f;
}

bool URPGCharacterMovementComponent::IsApproachTargetValid() const
{
	const ACharacter* Target = ApproachTarget.Get();
	if (!Target || Target->GetWorld() != GetWorld() || !ApproachProfile.IsValid()
		|| !UE::IronicRPG::Combat::IsActorAvailable(Target) || Target->GetActorLocation().ContainsNaN()) { return false; }
	const FVector Offset = Target->GetActorLocation() - UpdatedComponent->GetComponentLocation();
	const float FeetDifference = Offset.Z - Target->GetCapsuleComponent()->GetScaledCapsuleHalfHeight()
		+ CharacterOwner->GetCapsuleComponent()->GetScaledCapsuleHalfHeight();
	if (FMath::Abs(FeetDifference) > 20.0f
		|| FVector::Dist(Target->GetActorLocation(), ApproachInitialTargetLocation) > ApproachSettings.TargetDriftLimit
		|| (ApproachSettings.MaxStartAngle < 180.0f && !Offset.GetSafeNormal2D().IsNearlyZero()
			&& FVector::DotProduct(ApproachInitialDirection, Offset.GetSafeNormal2D())
			< FMath::Cos(FMath::DegreesToRadians(ApproachSettings.MaxStartAngle)))) { return false; }
	FCombatTargetingContext Context;
	Context.SourceActor = CharacterOwner;
	Context.QueryOrigin = UpdatedComponent->GetComponentLocation();
	Context.AimDirection = ApproachInitialDirection;
	Context.ExplicitCandidates = { ApproachTarget.Get() };
	const auto* RPGAbility = Cast<URPGGameplayAbility>(ApproachSource.Get());
	return RPGAbility && RPGAbility->IsActionTargetFromPlayerView()
		? UCombatTargetingLibrary::ValidateTargetEligibility(ApproachProfile.Get(), Context, ApproachTarget.Get())
		: UCombatTargetingLibrary::ValidateTarget(ApproachProfile.Get(), Context, ApproachTarget.Get());
}

EAbilityApproachResult URPGCharacterMovementComponent::BeginActionApproach(UObject* Source, FGuid CastingHandle, ACharacter* Target,
	const UCombatTargetingProfile* Profile, const FAbilityApproachAssistSettings& Settings, FGuid& OutHandle)
{
	if (bExecutingApproach || OutHandle.IsValid() || ApproachStatus.Result == EAbilityApproachResult::Active)
	{
		return EAbilityApproachResult::OwnershipLost;
	}
	if (!Settings.bEnabled || !Settings.IsConfigurationValid()) { return EAbilityApproachResult::InvalidSettings; }
	if (!IsValid(Source) || !IsValid(Target) || !IsValid(Profile)) { return EAbilityApproachResult::TargetInvalid; }
	ApproachSource = Source;
	ApproachCastingHandle = CastingHandle;
	ApproachController = CharacterOwner ? CharacterOwner->GetController() : nullptr;
	if (!HasActionApproachAuthority()) { return EAbilityApproachResult::Unsupported; }
	ApproachSettings = Settings;
	ApproachTarget = Target;
	ApproachProfile = Profile;
	ApproachInitialDirection = CharacterOwner->GetActorForwardVector().GetSafeNormal2D();
	ApproachInitialTargetLocation = Target->GetActorLocation();
	ApproachExpectedLocation = UpdatedComponent->GetComponentLocation();
	if (!IsApproachTargetValid()) { return EAbilityApproachResult::TargetInvalid; }
	FVector Ground;
	if (!CheckApproachGround(ApproachExpectedLocation, Ground)) { return EAbilityApproachResult::UnsafeGround; }
	const float Desired = CharacterOwner->GetCapsuleComponent()->GetScaledCapsuleRadius()
		+ Target->GetCapsuleComponent()->GetScaledCapsuleRadius() + Settings.DesiredSurfaceGap;
	const double Needed = FMath::Max(0.0, FVector::Dist2D(ApproachExpectedLocation, Target->GetActorLocation()) - Desired);
	if (Needed <= Settings.ArrivalTolerance) { return EAbilityApproachResult::Reached; }
	if (Needed > Settings.MaxTravelDistance) { return EAbilityApproachResult::OutOfBudget; }
	if (Needed > Settings.MaxSpeed * Settings.MaxDuration) { return EAbilityApproachResult::InsufficientTime; }
	ApproachHandle = FGuid::NewGuid();
	OutHandle = ApproachHandle;
	ApproachStatus = FAbilityApproachStatus();
	ApproachStatus.Result = EAbilityApproachResult::Active;
	ApproachElapsed = 0.0f;
	ApproachStartTime = GetWorld()->GetTimeSeconds();
	return EAbilityApproachResult::Active;
}

FAbilityApproachStatus URPGCharacterMovementComponent::GetActionApproachStatus(const UObject* Source, FGuid Handle) const
{
	if (Handle.IsValid() && Handle == ApproachHandle && ApproachSource.Get() == Source) { return ApproachStatus; }
	FAbilityApproachStatus Result;
	Result.Result = EAbilityApproachResult::OwnershipLost;
	return Result;
}

void URPGCharacterMovementComponent::StopActionApproach(const UObject* Source, FGuid Handle)
{
	if (Handle.IsValid() && Handle == ApproachHandle && ApproachSource.Get() == Source) { FinishActionApproach(EAbilityApproachResult::Stopped); }
}

void URPGCharacterMovementComponent::FinishActionApproach(EAbilityApproachResult Result)
{
	if (ApproachStatus.Result == EAbilityApproachResult::Active) { ApproachStatus.Result = Result; }
}

void URPGCharacterMovementComponent::TickActionApproach(float DeltaTime)
{
	if (ApproachStatus.Result != EAbilityApproachResult::Active || bExecutingApproach) { return; }
	if (!HasActionApproachAuthority() || FVector::Dist(UpdatedComponent->GetComponentLocation(), ApproachExpectedLocation) > 1.0)
	{
		FinishActionApproach(EAbilityApproachResult::OwnershipLost);
		return;
	}
	if (!IsApproachTargetValid()) { FinishActionApproach(EAbilityApproachResult::TargetInvalid); return; }
	if (!FMath::IsFinite(DeltaTime) || DeltaTime <= 0.0f) { return; }
	TGuardValue<bool> ExecutingGuard(bExecutingApproach, true);
	const FGuid TickHandle = ApproachHandle;
	const double BeforeStep = FMath::Max(double(ApproachElapsed), GetWorld()->GetTimeSeconds() - ApproachStartTime - DeltaTime);
	float TimeRemaining = FMath::Min(double(DeltaTime), FMath::Max(0.0, ApproachSettings.MaxDuration - BeforeStep));
	if (TimeRemaining <= 0.0f) { FinishActionApproach(EAbilityApproachResult::Expired); return; }
	ApproachElapsed = BeforeStep + TimeRemaining;
	float FrameDistance = FMath::Min(ApproachSettings.MaxSpeed * TimeRemaining, ApproachSettings.MaxTravelDistance - ApproachStatus.TravelDistance);
	const float Desired = CharacterOwner->GetCapsuleComponent()->GetScaledCapsuleRadius()
		+ ApproachTarget->GetCapsuleComponent()->GetScaledCapsuleRadius() + ApproachSettings.DesiredSurfaceGap;
	for (int32 Step = 0; Step < 8 && FrameDistance > UE_SMALL_NUMBER; ++Step)
	{
		if (!HasActionApproachAuthority()) { FinishActionApproach(EAbilityApproachResult::OwnershipLost); return; }
		if (!IsApproachTargetValid()) { FinishActionApproach(EAbilityApproachResult::TargetInvalid); return; }
		const FVector Start = UpdatedComponent->GetComponentLocation();
		const FVector Offset = ApproachTarget->GetActorLocation() - Start;
		const double Needed = FMath::Max(0.0, Offset.Size2D() - Desired);
		if (Needed <= ApproachSettings.ArrivalTolerance) { FinishActionApproach(EAbilityApproachResult::Reached); return; }
		const double Distance = FMath::Min3(double(FrameDistance), Needed, 20.0);
		FVector GroundStart;
		FVector End;
		if (!CheckApproachGround(Start, GroundStart) || !CheckApproachGround(Start + Offset.GetSafeNormal2D() * Distance, End))
		{
			FinishActionApproach(EAbilityApproachResult::UnsafeGround);
			return;
		}
		FVector Delta = End - Start;
		if (Delta.Size() > FrameDistance + UE_KINDA_SMALL_NUMBER) { FinishActionApproach(EAbilityApproachResult::OutOfBudget); return; }
		FHitResult Hit;
		bool bSafe = true;
		FVector AppliedLocation;
		{
			FScopedMovementUpdate Move(UpdatedComponent, EScopedUpdate::DeferredUpdates);
			// MoveUpdatedComponent sweeps without depenetrating or pushing other actors.
			MoveUpdatedComponent(Delta, UpdatedComponent->GetComponentQuat(), true, &Hit);
			FVector ActualGround;
			bSafe = !Hit.bStartPenetrating && CheckApproachGround(UpdatedComponent->GetComponentLocation(), ActualGround);
			if (!bSafe) { Move.RevertMove(); }
			AppliedLocation = UpdatedComponent->GetComponentLocation();
		}
		// Deferred overlap notifications can synchronously cancel the GA or end the actor.
		if (ApproachHandle != TickHandle || ApproachStatus.Result != EAbilityApproachResult::Active) { return; }
		if (!HasActionApproachAuthority()) { FinishActionApproach(EAbilityApproachResult::OwnershipLost); return; }
		if (!UpdatedComponent->GetComponentLocation().Equals(AppliedLocation, 1.0))
		{
			FinishActionApproach(EAbilityApproachResult::OwnershipLost);
			return;
		}
		const float Moved = FVector::Dist(Start, UpdatedComponent->GetComponentLocation());
		ApproachExpectedLocation = UpdatedComponent->GetComponentLocation();
		ApproachStatus.TravelDistance += Moved;
		FrameDistance -= Moved;
		if (!bSafe) { FinishActionApproach(EAbilityApproachResult::UnsafeGround); return; }
		if (Hit.IsValidBlockingHit() || Moved <= UE_SMALL_NUMBER) { FinishActionApproach(EAbilityApproachResult::Blocked); return; }
	}
	if (!IsApproachTargetValid()) { FinishActionApproach(EAbilityApproachResult::TargetInvalid); return; }
	if (FVector::Dist2D(UpdatedComponent->GetComponentLocation(), ApproachTarget->GetActorLocation()) <= Desired + ApproachSettings.ArrivalTolerance)
	{
		FinishActionApproach(EAbilityApproachResult::Reached);
	}
	else if (ApproachStatus.TravelDistance >= ApproachSettings.MaxTravelDistance - UE_KINDA_SMALL_NUMBER)
	{
		FinishActionApproach(EAbilityApproachResult::OutOfBudget);
	}
	else if (ApproachElapsed >= ApproachSettings.MaxDuration || FrameDistance > UE_SMALL_NUMBER)
	{
		FinishActionApproach(EAbilityApproachResult::Expired);
	}
}
