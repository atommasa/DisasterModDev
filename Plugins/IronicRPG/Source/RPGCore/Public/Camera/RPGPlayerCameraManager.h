// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Camera/PlayerCameraManager.h"
#include "RPGPlayerCameraManager.generated.h"

class URPGSpringArmComponent;

/**
 * 
 */
UCLASS()
class RPGCORE_API ARPGPlayerCameraManager : public APlayerCameraManager
{
	GENERATED_BODY()
	
protected:
    virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
    virtual void UpdateCamera(float DeltaTime) override;

public:
    virtual void SetViewTarget(AActor* NewViewTarget, FViewTargetTransitionParams TransitionParams = FViewTargetTransitionParams()) override;
    uint64 AcquireCameraControl(UObject* Requester);
    bool OwnsCameraControl(const UObject* Requester, uint64 Token) const;
    bool SetControlledViewTarget(UObject* Requester, uint64 Token, AActor* Target, FViewTargetTransitionParams Params);
    bool HoldGameplayView(UObject* Requester, uint64 Token);
    bool ResumeGameplayView(UObject* Requester, uint64 Token, AActor* Target);
    void ReleaseCameraControl(const UObject* Requester, uint64 Token);
    bool HasCameraControlOwner() const { return CameraControlOwner.IsValid(); }

public:
    using FPathFunction = TFunction<FVector(FVector, FVector, FVector, float)>;
    using FOnFinished = TFunction<void(FVector, FRotator)>;
	uint64 GetActorCameraTransitionId() const { return bTransitionActive ? TransitionRevision : 0; }
	bool CancelActorCameraTransition(uint64 TransitionId);

    virtual void ActorCameraViewTransition(
        AActor* NewTargetActor,
        float Duration = 0.f,
        FPathFunction PathFunction = nullptr,
        FOnFinished OnFinished = nullptr,
        bool bKeepViewDirection = true
    );

private:
    void CompleteTransition(const FVector& Location, const FRotator& ControlRotation);
    void ResetTransition();

private:
    TWeakObjectPtr<UObject> CameraControlOwner;
    uint64 CameraControlRevision = 0;
    TOptional<FMinimalViewInfo> HeldGameplayView;
    TOptional<float> HeldGameplayArmLength;
    TOptional<FMinimalViewInfo> GameplayResumeView;
    float GameplayResumeElapsed = 0.0f;

private:
    bool bTransitionActive = false;
	uint64 TransitionRevision = 0;
    bool bKeepTransitionViewDirection = true;
    float TransitionDuration = 0.f;
    float TransitionElapsed = 0.f;

    TWeakObjectPtr<AActor> TargetActor;
    TWeakObjectPtr<URPGSpringArmComponent> TransitionSpringArm;
    FMinimalViewInfo StartView;
    FVector ControlPos;

    FPathFunction PathFunc;
    FOnFinished FinishCallback;
};
