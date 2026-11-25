// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Tasks/StateTreeAITask.h"
#include "StateTree/MeleeContactSettings.h"
#include "StateTreeStrafeAroundPlayerTask.generated.h"

class AAIController;
class ACharacter;
class UAITask_MoveTo;

UENUM(BlueprintType)
enum class ECombatPositioningPhase : uint8
{
	Chase,
	Approach,
	Strafe
};

USTRUCT()
struct RPGAI_API FStateTreeStrafeAroundPlayerInstanceData
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, Category = Context)
	TObjectPtr<AAIController> AIController = nullptr;

	/** Bind the currently visible engagement target; the task does not query an unseen target. */
	UPROPERTY(EditAnywhere, Category = Input)
	TObjectPtr<AActor> TargetActor = nullptr;

	/** Walking speed for distant pursuit and approach to the reserved slot. */
	UPROPERTY(EditAnywhere, Category = Parameter, meta=(ClampMin="1.0", Units="cm/s"))
	float ApproachSpeed = 450.0f;

	/** Start reserving a combat slot before reaching the combat distance band. */
	UPROPERTY(EditAnywhere, Category = Parameter, meta=(ClampMin="1.0", Units="cm"))
	float PositioningEnterDistance = 600.0f;

	/** Release positioning only beyond this larger distance. */
	UPROPERTY(EditAnywhere, Category = Parameter, meta=(ClampMin="1.0", Units="cm"))
	float PositioningExitDistance = 800.0f;

	UPROPERTY(EditAnywhere, Category = Parameter, meta=(ClampMin="1.0", Units="cm"))
	float StrafeEnterDistance = 450.0f;

	UPROPERTY(EditAnywhere, Category = Parameter, meta=(ClampMin="1.0", Units="cm"))
	float StrafeExitDistance = 550.0f;

	/** Walking speed during local positioning. */
	UPROPERTY(EditAnywhere, Category = Parameter, meta=(ClampMin="1.0", Units="cm/s"))
	float StrafeSpeed = 180.0f;

	UPROPERTY(EditAnywhere, Category = Parameter, meta=(ClampMin="0.1", Units="s"))
	float MinSlotChangeTime = 2.0f;

	UPROPERTY(EditAnywhere, Category = Parameter, meta=(ClampMin="0.1", Units="s"))
	float MaxSlotChangeTime = 4.0f;

	/** Horizontal distance between actor centers, in cm. */
	UPROPERTY(EditAnywhere, Category = Parameter, meta=(ClampMin="1.0", Units="cm"))
	float MinTargetDistance = 220.0f;

	UPROPERTY(EditAnywhere, Category = Parameter, meta=(ClampMin="1.0", Units="cm"))
	float MaxTargetDistance = 320.0f;

	/** Start angular correction only beyond this error after settling. */
	UPROPERTY(EditAnywhere, Category = Parameter, meta=(ClampMin="0.1", ClampMax="22.5", Units="deg"))
	float AngleCorrectionStart = 20.0f;

	/** Stop angular correction inside this smaller error. */
	UPROPERTY(EditAnywhere, Category = Parameter, meta=(ClampMin="0.0", Units="deg"))
	float AngleCorrectionStop = 8.0f;

	/** Distance correction stops this far inside the allowed band; clamped to half its width. */
	UPROPERTY(EditAnywhere, Category = Parameter, meta=(ClampMin="0.0", Units="cm"))
	float DistanceCorrectionInset = 20.0f;

	/** Minimum interval between navigation updates. */
	UPROPERTY(EditAnywhere, Category = Parameter, meta=(ClampMin="0.05", Units="s"))
	float MoveUpdateInterval = 0.15f;

	/** Extra space reserved around the character capsule. */
	UPROPERTY(EditAnywhere, Category = Parameter, meta=(ClampMin="0.0", Units="cm"))
	float SlotPadding = 20.0f;

	/** Limits ordinary movement while an admitted melee attacker approaches this character. */
	UPROPERTY(EditAnywhere, Category = Parameter)
	FMeleeContactSettings MeleeContact;

	UPROPERTY(EditAnywhere, Category = Output)
	bool bMeleeContactActive = false;

	UPROPERTY(EditAnywhere, Category = Output)
	bool bMeleeContactHolding = false;

	UPROPERTY(EditAnywhere, Category = Parameter)
	bool bDrawDebug = false;

	UPROPERTY(EditAnywhere, Category = Output)
	ECombatPositioningPhase Phase = ECombatPositioningPhase::Strafe;

	UPROPERTY(EditAnywhere, Category = Output)
	int32 SlotIndex = INDEX_NONE;

	UPROPERTY(EditAnywhere, Category = Output)
	FVector Destination = FVector::ZeroVector;

	UPROPERTY(Transient)
	TObjectPtr<UAITask_MoveTo> MoveTask = nullptr;

	TWeakObjectPtr<ACharacter> BoundCharacter;
	TWeakObjectPtr<AAIController> BoundController;
	TWeakObjectPtr<AActor> BoundTarget;
	TWeakObjectPtr<AActor> PreviousFocus;
	FVector PreviousFocalPoint = FVector::ZeroVector;
	float PreviousSpeed = 0.0f;
	float AppliedSpeed = 0.0f;
	float SlotTimeRemaining = 0.0f;
	float MoveTimeRemaining = 0.0f;
	float BlockedTime = 0.0f;
	int32 SourceSlot = INDEX_NONE;
	bool bPreviousOrientToMovement = false;
	bool bPreviousControllerRotation = false;
	bool bCorrectAngle = false;
	bool bCorrectDistance = false;
	bool bConfigured = false;
};

/** Persistent chase, approach and eight-slot strafe action. Returns Running until interrupted or its target is lost. */
USTRUCT(meta=(DisplayName="RPG Combat Positioning", Category="RPG|AI"))
struct RPGAI_API FStateTreeStrafeAroundPlayerTask : public FStateTreeAIActionTaskBase
{
	GENERATED_BODY()
public:
	using FInstanceDataType = FStateTreeStrafeAroundPlayerInstanceData;
	FStateTreeStrafeAroundPlayerTask();
	virtual const UStruct* GetInstanceDataType() const override { return FInstanceDataType::StaticStruct(); }
	virtual EStateTreeRunStatus EnterState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;
	virtual EStateTreeRunStatus Tick(FStateTreeExecutionContext& Context, float DeltaTime) const override;
	virtual void ExitState(FStateTreeExecutionContext& Context, const FStateTreeTransitionResult& Transition) const override;

private:
	static EStateTreeRunStatus Update(FInstanceDataType& Data, float DeltaTime);
	static void Cleanup(FInstanceDataType& Data);
};
