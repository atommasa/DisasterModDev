// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "Abilities/Tasks/AbilityTask.h"
#include "Characters/CombatSignalSubsystem.h"
#include "Targeting/AbilityApproachTypes.h"
#include "AbilityTask_MeleeContactWindow.generated.h"
class UCombatTargetingProfile;
class AController;

/** Independent of approach completion: a phase can retain contact after reaching its destination. */
UCLASS()
class RPGCORE_API UAbilityTask_MeleeContactWindow : public UAbilityTask
{
	GENERATED_BODY()
public:
	UAbilityTask_MeleeContactWindow(const FObjectInitializer& Initializer);
	static UAbilityTask_MeleeContactWindow* Create(UGameplayAbility* Owner, AActor* Target,
		const UCombatTargetingProfile* Profile, const FAbilityApproachAssistSettings& Settings);
	void ObserveHitWindow(UObject* Notify);
	void EndHitWindow(UObject* Notify);
	virtual void Activate() override;
	virtual void TickTask(float DeltaTime) override;
protected:
	virtual void OnDestroy(bool bAbilityEnded) override;
private:
	bool IsContactValid() const;
	void OnStopEvent(const FGameplayEventData* Payload);
private:
	TWeakObjectPtr<UObject> HitWindowNotify;
	FMeleeContactWindow Window;
	TWeakObjectPtr<AController> Controller;
	TWeakObjectPtr<UCombatSignalSubsystem> Signals;
	UPROPERTY()
	TObjectPtr<const UCombatTargetingProfile> Profile;
	FAbilityApproachAssistSettings Settings;
	float Elapsed = 0.0f;
	bool bPublished = false;
	FDelegateHandle StopEventHandle;
};
