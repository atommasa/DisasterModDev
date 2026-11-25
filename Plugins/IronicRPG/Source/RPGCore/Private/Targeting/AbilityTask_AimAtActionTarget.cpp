// Copyright Ironic Studio. All Rights Reserved.
#include "Targeting/AbilityTask_AimAtActionTarget.h"
#include "Targeting/CombatTargetingLibrary.h"
#include "Targeting/CombatTargetingProfile.h"
#include "Characters/CombatActorValidation.h"
#include "Abilities/GameplayAbility.h"
#include "Abilities/RPGGameplayAbility.h"
#include "AbilitySystemComponent.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"

namespace CombatAimRotation
{
	// Weak keys and values never keep a world alive. Entries are removed on task destruction.
	TMap<TWeakObjectPtr<ACharacter>, TWeakObjectPtr<UAbilityTask_AimAtActionTarget>> Owners;
}

UAbilityTask_AimAtActionTarget::UAbilityTask_AimAtActionTarget(const FObjectInitializer& Initializer) : Super(Initializer)
{
	bTickingTask = true;
}

UAbilityTask_AimAtActionTarget* UAbilityTask_AimAtActionTarget::Create(UGameplayAbility* Owner, AActor* InTarget,
	const UCombatTargetingProfile* InProfile, const FAbilityAimAssistSettings& InSettings)
{
	auto* Task = NewAbilityTask<UAbilityTask_AimAtActionTarget>(Owner);
	Task->Target = InTarget;
	Task->Profile = InProfile;
	Task->Settings = InSettings;
	return Task;
}

void UAbilityTask_AimAtActionTarget::Activate()
{
	Super::Activate();
	ACharacter* Avatar = Ability ? Cast<ACharacter>(Ability->GetAvatarActorFromActorInfo()) : nullptr;
	if (!Avatar || !Avatar->HasAuthority() || !Target.IsValid() || !Profile || !Settings.bEnabled
		|| !FMath::IsFinite(Settings.DegreesPerSecond) || Settings.DegreesPerSecond <= 0.0f
		|| !FMath::IsFinite(Settings.MaxCorrectionAngle) || Settings.MaxCorrectionAngle < 0.0f || Settings.MaxCorrectionAngle > 180.0f
		|| !FMath::IsFinite(Settings.MaxDuration) || Settings.MaxDuration <= 0.0f || Avatar->IsPlayingRootMotion())
	{
		EndTask();
		return;
	}
	Character = Avatar;
	Controller = Avatar->GetController();
	if (const auto* Previous = CombatAimRotation::Owners.Find(Avatar))
	{
		if (UAbilityTask_AimAtActionTarget* Task = Previous->Get()) { Task->EndTask(); }
	}
	CombatAimRotation::Owners.Add(Avatar, this);
	bOwnsRotation = true;
	UCharacterMovementComponent* Movement = Avatar->GetCharacterMovement();
	bPreviousOrientToMovement = Movement->bOrientRotationToMovement;
	bPreviousDesiredRotation = Movement->bUseControllerDesiredRotation;
	bPreviousControllerYaw = Avatar->bUseControllerRotationYaw;
	Movement->bOrientRotationToMovement = false;
	Movement->bUseControllerDesiredRotation = false;
	Avatar->bUseControllerRotationYaw = false;
	InitialYaw = Avatar->GetActorRotation().Yaw;
	if (Settings.StopEventTag.IsValid() && AbilitySystemComponent.IsValid())
	{
		StopEventHandle = AbilitySystemComponent->GenericGameplayEventCallbacks.FindOrAdd(Settings.StopEventTag)
			.AddUObject(this, &ThisClass::OnStopEvent);
	}
}

void UAbilityTask_AimAtActionTarget::TickTask(float DeltaTime)
{
	Super::TickTask(DeltaTime);
	ACharacter* Avatar = Character.Get();
	if (!bOwnsRotation || !Avatar || !Ability || Ability->GetAvatarActorFromActorInfo() != Avatar
		|| Avatar->GetController() != Controller.Get() || !UE::IronicRPG::Combat::IsActorAvailable(Avatar)
		|| !Target.IsValid() || Avatar->IsPlayingRootMotion() || !FMath::IsFinite(DeltaTime) || DeltaTime < 0.0f)
	{
		EndTask();
		return;
	}
	if (!bTracking) { return; }
	const float StepTime = FMath::Min(DeltaTime, FMath::Max(0.0f, Settings.MaxDuration - Elapsed));
	Elapsed += DeltaTime;
	FCombatTargetingContext Context;
	Context.SourceActor = Avatar;
	Context.QueryOrigin = Avatar->GetActorLocation();
	Context.AimDirection = Avatar->GetActorForwardVector();
	Context.ExplicitCandidates = { Target.Get() };
	const auto* RPGAbility = Cast<URPGGameplayAbility>(Ability);
	const bool bValid = RPGAbility && RPGAbility->IsActionTargetFromPlayerView()
		? UCombatTargetingLibrary::ValidateTargetEligibility(Profile, Context, Target.Get())
		: UCombatTargetingLibrary::ValidateTarget(Profile, Context, Target.Get());
	if (!bValid) { CloseTracking(); return; }
	const FVector Offset = Target->GetActorLocation() - Avatar->GetActorLocation();
	if (!Offset.IsNearlyZero())
	{
		const float DesiredYaw = Offset.Rotation().Yaw;
		if (FMath::Abs(FMath::FindDeltaAngleDegrees(InitialYaw, DesiredYaw)) > Settings.MaxCorrectionAngle) { CloseTracking(); return; }
		FRotator Rotation = Avatar->GetActorRotation();
		Rotation.Yaw += FMath::Clamp(FMath::FindDeltaAngleDegrees(Rotation.Yaw, DesiredYaw),
			-Settings.DegreesPerSecond * StepTime, Settings.DegreesPerSecond * StepTime);
		Avatar->SetActorRotation(Rotation);
	}
	if (Elapsed >= Settings.MaxDuration) { CloseTracking(); }
}

void UAbilityTask_AimAtActionTarget::OnStopEvent(const FGameplayEventData* Payload) { CloseTracking(); }

void UAbilityTask_AimAtActionTarget::OnDestroy(bool bAbilityEnded)
{
	if (AbilitySystemComponent.IsValid() && Settings.StopEventTag.IsValid())
	{
		if (auto* Delegate = AbilitySystemComponent->GenericGameplayEventCallbacks.Find(Settings.StopEventTag)) { Delegate->Remove(StopEventHandle); }
	}
	ACharacter* Avatar = Character.Get();
	const auto* Current = CombatAimRotation::Owners.Find(Character);
	if (bOwnsRotation && Current && Current->Get() == this)
	{
		CombatAimRotation::Owners.Remove(Character);
		if (Avatar)
		{
			UCharacterMovementComponent* Movement = Avatar->GetCharacterMovement();
			// Preserve externally changed settings rather than forcing our original values over them.
			if (!Movement->bOrientRotationToMovement) { Movement->bOrientRotationToMovement = bPreviousOrientToMovement; }
			if (!Movement->bUseControllerDesiredRotation) { Movement->bUseControllerDesiredRotation = bPreviousDesiredRotation; }
			if (!Avatar->bUseControllerRotationYaw) { Avatar->bUseControllerRotationYaw = bPreviousControllerYaw; }
		}
	}
	bOwnsRotation = false;
	Super::OnDestroy(bAbilityEnded);
}
