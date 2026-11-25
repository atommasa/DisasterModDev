// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "Abilities/Tasks/AbilityTask.h"
#include "Targeting/AbilityApproachTypes.h"
#include "AbilityTask_ApproachActionTarget.generated.h"
class URPGCharacterMovementComponent;
class UCombatTargetingProfile;
class ACharacter;

UCLASS()
class RPGCORE_API UAbilityTask_ApproachActionTarget : public UAbilityTask
{
	GENERATED_BODY()
public:
	UAbilityTask_ApproachActionTarget(const FObjectInitializer& Initializer);
	static UAbilityTask_ApproachActionTarget* Create(UGameplayAbility* Owner, URPGCharacterMovementComponent* Movement,
		FGuid CastingHandle, ACharacter* Target, const UCombatTargetingProfile* Profile, const FAbilityApproachAssistSettings& Settings);
	virtual void Activate() override;
	virtual void TickTask(float DeltaTime) override;
	virtual void OnDestroy(bool bAbilityEnded) override;
	FAbilityApproachStatus GetApproachStatus() const;
private:
	void OnStopEvent(const FGameplayEventData* Payload);
private:
	TWeakObjectPtr<URPGCharacterMovementComponent> Movement;
	TWeakObjectPtr<ACharacter> Target;
	TWeakObjectPtr<ACharacter> Avatar;
	TWeakObjectPtr<const UCombatTargetingProfile> Profile;
	FGuid CastingHandle;
	FGuid ApproachHandle;
	FAbilityApproachAssistSettings Settings;
	FAbilityApproachStatus LastStatus;
	FDelegateHandle StopEventHandle;
};
