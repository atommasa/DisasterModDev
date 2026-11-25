// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "Abilities/Tasks/AbilityTask.h"
#include "Targeting/CombatTargetingTypes.h"
#include "AbilityTask_AimAtActionTarget.generated.h"
class ACharacter;
class AController;
class UCombatTargetingProfile;

/** A bounded rotation window; each character has at most one active rotation writer. */
UCLASS()
class RPGCORE_API UAbilityTask_AimAtActionTarget : public UAbilityTask
{
	GENERATED_BODY()
public:
	UAbilityTask_AimAtActionTarget(const FObjectInitializer& Initializer);
	static UAbilityTask_AimAtActionTarget* Create(UGameplayAbility* Owner, AActor* Target,
		const UCombatTargetingProfile* Profile, const FAbilityAimAssistSettings& Settings);
	virtual void Activate() override;
	virtual void TickTask(float DeltaTime) override;
	virtual void OnDestroy(bool bAbilityEnded) override;
	// Keep competing rotation suppressed until the owning phase ends.
	void CloseTracking() { bTracking = false; }
private:
	void OnStopEvent(const FGameplayEventData* Payload);
private:
	UPROPERTY()
	TObjectPtr<const UCombatTargetingProfile> Profile;
	FAbilityAimAssistSettings Settings;
	TWeakObjectPtr<AActor> Target;
	TWeakObjectPtr<ACharacter> Character;
	TWeakObjectPtr<AController> Controller;
	FDelegateHandle StopEventHandle;
	float InitialYaw = 0.0f;
	float Elapsed = 0.0f;
	bool bOwnsRotation = false;
	bool bTracking = true;
	bool bPreviousOrientToMovement = false;
	bool bPreviousDesiredRotation = false;
	bool bPreviousControllerYaw = false;
};
