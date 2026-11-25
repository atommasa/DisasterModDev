// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Camera/PlayerCameraManager.h"
#include "RPGPlayerCameraManager.generated.h"

/**
 * 
 */
UCLASS()
class RPGCORE_API ARPGPlayerCameraManager : public APlayerCameraManager
{
	GENERATED_BODY()
	
protected:
    virtual void UpdateCamera(float DeltaTime) override;

public:
    virtual void SetViewTarget(AActor* NewViewTarget, FViewTargetTransitionParams TransitionParams = FViewTargetTransitionParams()) override;
    uint64 AcquireCameraControl(UObject* Requester);
    bool OwnsCameraControl(const UObject* Requester, uint64 Token) const;
    bool SetControlledViewTarget(UObject* Requester, uint64 Token, AActor* Target, FViewTargetTransitionParams Params);
    void ReleaseCameraControl(const UObject* Requester, uint64 Token);

public:
    using FPathFunction = TFunction<FVector(FVector, FVector, FVector, float)>;
    using FOnFinished = TFunction<void(FVector, FRotator)>;

    virtual void ActorCameraViewTransition(
        AActor* NewTargetActor,
        float Duration = 0.f,
        FPathFunction PathFunction = nullptr,
        FOnFinished OnFinished = nullptr,
        bool bKeepViewDirection = true
    );

private:
    void CaculateDesiredEndPosition();

private:
    TWeakObjectPtr<UObject> CameraControlOwner;
    uint64 CameraControlRevision = 0;

private:
    bool bTransitionActive = false;
    float TransitionDuration = 0.f;
    float TransitionElapsed = 0.f;

    TWeakObjectPtr<AActor> TargetActor = nullptr;

    FVector StartPos;
    FRotator StartRot;
    FVector EndPos;
    FRotator EndRot;
    FVector ControlPos;

    FPathFunction PathFunc;
    FOnFinished FinishCallback;
};
