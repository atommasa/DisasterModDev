// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Targeting/AbilityApproachTypes.h"
#include "RPGCharacterMovementComponent.generated.h"

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FRPGMovementInputEvent);

/**
 * URPGCharacterMovementComponent is a custom character movement component for RPG characters.
 */
UCLASS(meta=(BlueprintSpawnableComponent))
class RPGCORE_API URPGCharacterMovementComponent : public UCharacterMovementComponent
{
	GENERATED_BODY()
	
public:
	URPGCharacterMovementComponent();

	virtual void RequestDirectMove(const FVector& MoveVelocity, bool bForceMaxSpeed) override;
	virtual void RequestPathMove(const FVector& MoveInput) override;
	virtual void StopActiveMovement() override;
	virtual float GetMaxSpeed() const override;

	bool TryBeginPartySwitchMovement(UObject* Source, FGuid RequestId, float MoveSpeed);
	bool SetPartySwitchVelocity(const UObject* Source, FGuid RequestId, const FVector& MoveVelocity);
	bool EndPartySwitchMovement(const UObject* Source, FGuid RequestId);
	bool HasPartySwitchMovement() const { return PartySwitchMovementSource.IsValid(); }

	// Records external mode requests while casting locks temporarily enforce MOVE_None.
	virtual void SetMovementMode(EMovementMode NewMovementMode, uint8 NewCustomMode = 0) override;

	// Publishes the handle before movement callbacks can synchronously end the source ability.
	bool AcquireCastingMovementLock(UObject* Source, FGuid& OutHandle);
	bool ReleaseCastingMovementLock(const UObject* Source, FGuid Handle);

	// Authorizes only this casting source; normal input and path following remain disabled.
	EAbilityApproachResult BeginActionApproach(UObject* Source, FGuid CastingHandle, ACharacter* Target,
		const class UCombatTargetingProfile* Profile, const FAbilityApproachAssistSettings& Settings, FGuid& OutHandle);
	FAbilityApproachStatus GetActionApproachStatus(const UObject* Source, FGuid Handle) const;
	void StopActionApproach(const UObject* Source, FGuid Handle);

public:
	// A snapshot of the input state published by the last movement tick, never derived from velocity.
	UFUNCTION(BlueprintPure, Category = "Character Movement|Input")
	bool HasMovementInput() const { return bHasMovementInput; }

	// Fired once when movement input changes from absent to present, regardless of actual velocity.
	UPROPERTY(BlueprintAssignable, Category = "Character Movement|Input")
	FRPGMovementInputEvent OnMovementInputStarted;

	// Fired once when movement input changes from present to absent, even while still coasting.
	UPROPERTY(BlueprintAssignable, Category = "Character Movement|Input")
	FRPGMovementInputEvent OnMovementInputStopped;

	UPROPERTY(BlueprintReadOnly, Category = "Character Movement")
	class ABaseCharacter* RPGCharacterOwner = nullptr;

protected:
	virtual void InitializeComponent() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

	virtual void UpdateCharacterStateBeforeMovement(float DeltaSeconds) override;
	virtual bool ShouldComputeAccelerationToReachRequestedVelocity(float RequestedSpeed) const override;

	virtual void TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction) override;

public:
	UFUNCTION(BlueprintCallable, Category = "Character Movement")
	virtual void CharacterMove(const FVector& Direction, float Scale);

	UFUNCTION(BlueprintCallable, Category = "Character Movement")
	virtual void CharacterJump();

	UFUNCTION(BlueprintCallable, Category = "Character Movement")
	virtual void CharacterSprint();

	UFUNCTION(BlueprintCallable, Category = "Character Movement")
	virtual void CharacterDash();

public:
	UFUNCTION(BlueprintPure, Category = "Character Movement")
	float GetSpeed() const { return Velocity.Length(); }

	UFUNCTION(BlueprintPure, Category = "Character Movement")
	FVector GetVelocityDirection() const{ return Velocity.IsNearlyZero() ? FVector::ZeroVector : Velocity.GetSafeNormal(); }

public:
	void SmoothRotateToTargetDirection(float DeltaTime);
	void UpdateJumpRotateGraceTime(float DeltaTime);
	void ResetToWalkingSpeed();

	UPROPERTY(BlueprintReadOnly, Category = "Character Movement")
	FVector TargetDirection = FVector::ZeroVector;

protected:
	// Jumping adjustable time (e.g. turn within 0.2 seconds)
	UPROPERTY(EditDefaultsOnly, Category = "Character Movement: Jumping / Falling")
	float JumpRotateGraceDuration = 0.2f;

	float JumpRotateGraceTimeRemaining = 0.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Character Movement: Sprint", meta = (ClampMin = "0", UIMin = "0", ForceUnits = "cm/s"))
	float MaxSprintSpeed = 1200.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Character Movement: Sprint", meta = (ClampMin = "0", UIMin = "0", ForceUnits = "cm/s"))
	float DashSpeed = 1200.0f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Character Movement: Sprint")
	int32 DashCount = 2;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category = "Character Movement: Sprint")
	float DashCooldown = 1.0f;

	float MaxWalkSpeedBeforeSprint = 0.0f;

private:
	void TickActionApproach(float DeltaTime);
	bool HasActionApproachAuthority() const;
	bool CheckApproachGround(const FVector& Position, FVector& GroundedPosition) const;
	bool IsApproachTargetValid() const;
	void FinishActionApproach(EAbilityApproachResult Result);

private:
	TWeakObjectPtr<UObject> ApproachSource;
	TWeakObjectPtr<ACharacter> ApproachTarget;
	TWeakObjectPtr<AController> ApproachController;
	TWeakObjectPtr<const UCombatTargetingProfile> ApproachProfile;
	FGuid ApproachHandle;
	FGuid ApproachCastingHandle;
	FAbilityApproachAssistSettings ApproachSettings;
	FAbilityApproachStatus ApproachStatus;
	FVector ApproachInitialDirection = FVector::ForwardVector;
	FVector ApproachInitialTargetLocation = FVector::ZeroVector;
	FVector ApproachExpectedLocation = FVector::ZeroVector;
	double ApproachStartTime = 0.0;
	float ApproachElapsed = 0.0f;
	bool bExecutingApproach = false;

private:
	bool bHasMovementInput = false;
	bool bHasDirectMovementInput = false;

	TWeakObjectPtr<UObject> PartySwitchMovementSource;
	FGuid PartySwitchMovementId;

	TMap<FGuid, TWeakObjectPtr<UObject>> CastingMovementLocks;
	EMovementMode MovementModeWithoutCasting = MOVE_None;
	uint8 CustomMovementModeWithoutCasting = 0;
	bool bEndingPlay = false;
	float PartySwitchMoveSpeed = 0.0f;

};
