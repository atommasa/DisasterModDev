// Copyright Ironic Studio. All Rights Reserved.


#include "Camera/RPGPlayerCameraManager.h"
#include "Camera/RPGSpringArmComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"

namespace
{
    constexpr float GameplayCameraResumeDuration = 0.12f;
}

uint64 ARPGPlayerCameraManager::AcquireCameraControl(UObject* Requester)
{
    if (!IsValid(Requester) || bTransitionActive || (CameraControlOwner.IsValid() && CameraControlOwner.Get() != Requester)) { return 0; }
    if (CameraControlOwner.Get() == Requester) { return CameraControlRevision; }
    CameraControlOwner = Requester;
    return ++CameraControlRevision;
}

bool ARPGPlayerCameraManager::OwnsCameraControl(const UObject* Requester, uint64 Token) const
{
    return Token != 0 && Token == CameraControlRevision && CameraControlOwner.IsValid() && CameraControlOwner.Get() == Requester;
}

void ARPGPlayerCameraManager::ReleaseCameraControl(const UObject* Requester, uint64 Token)
{
    if (!OwnsCameraControl(Requester, Token)) { return; }
    CameraControlOwner.Reset();
    ++CameraControlRevision;
    if (HeldGameplayView.IsSet())
    {
        HeldGameplayView.Reset();
        HeldGameplayArmLength.Reset();
        if (IsValid(PCOwner)) { Super::SetViewTarget(PCOwner->GetPawnOrSpectator()); }
    }
}

bool ARPGPlayerCameraManager::SetControlledViewTarget(UObject* Requester, uint64 Token, AActor* Target, FViewTargetTransitionParams Params)
{
    if (!OwnsCameraControl(Requester, Token)) { return false; }
    HeldGameplayView.Reset();
    HeldGameplayArmLength.Reset();
    GameplayResumeView.Reset();
    Super::SetViewTarget(Target, Params);
    return OwnsCameraControl(Requester, Token);
}

bool ARPGPlayerCameraManager::HoldGameplayView(UObject* Requester, uint64 Token)
{
    if (!OwnsCameraControl(Requester, Token) || !IsValid(PCOwner) || HeldGameplayView.IsSet()) { return false; }
    HeldGameplayView = GetCameraCacheView();
    GameplayResumeView.Reset();
    HeldGameplayArmLength.Reset();
    if (const APawn* Pawn = PCOwner->GetPawn())
    {
        if (const auto* Arm = Pawn->FindComponentByClass<URPGSpringArmComponent>()) { HeldGameplayArmLength = Arm->TargetArmLength; }
    }
    // A held view must survive UnPossess, which resets a view target that is the outgoing pawn.
    Super::SetViewTarget(PCOwner);
    return OwnsCameraControl(Requester, Token) && HeldGameplayView.IsSet();
}

bool ARPGPlayerCameraManager::ResumeGameplayView(UObject* Requester, uint64 Token, AActor* Target)
{
    if (!OwnsCameraControl(Requester, Token) || !HeldGameplayView.IsSet() || !IsValid(PCOwner)) { return false; }
    if (IsValid(Target))
    {
        if (auto* Arm = Target->FindComponentByClass<URPGSpringArmComponent>())
        {
            if (HeldGameplayArmLength.IsSet()) { Arm->TargetArmLength = HeldGameplayArmLength.GetValue(); }
            Arm->SetTransitionControlRotation(PCOwner->GetControlRotation());
            Arm->SetTransitionControlRotation({});
        }
    }

    Super::SetViewTarget(Target);
    if (!OwnsCameraControl(Requester, Token) || !HeldGameplayView.IsSet()) { return false; }
    GameplayResumeView = HeldGameplayView.GetValue();
    GameplayResumeElapsed = 0.0f;
    HeldGameplayView.Reset();
    HeldGameplayArmLength.Reset();
    return true;
}

void ARPGPlayerCameraManager::SetViewTarget(AActor* NewViewTarget, FViewTargetTransitionParams TransitionParams)
{
    if (CameraControlOwner.IsValid())
    {
        CameraControlOwner.Reset();
        ++CameraControlRevision;
    }
    HeldGameplayView.Reset();
    HeldGameplayArmLength.Reset();
    GameplayResumeView.Reset();
    Super::SetViewTarget(NewViewTarget, TransitionParams);
}

void ARPGPlayerCameraManager::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
    ResetTransition();
    Super::EndPlay(EndPlayReason);
}

void ARPGPlayerCameraManager::UpdateCamera(float DeltaTime)
{
    if (HeldGameplayView.IsSet())
    {
        if (CameraControlOwner.IsValid())
        {
            ViewTarget.POV = HeldGameplayView.GetValue();
            FillCameraCache(ViewTarget.POV);
            return;
        }
        HeldGameplayView.Reset();
        HeldGameplayArmLength.Reset();
        if (IsValid(PCOwner)) { Super::SetViewTarget(PCOwner->GetPawnOrSpectator()); }
    }

    if (!bTransitionActive)
    {
        Super::UpdateCamera(DeltaTime);
        if (GameplayResumeView.IsSet())
        {
            const float Alpha = FMath::Clamp(GameplayResumeElapsed / GameplayCameraResumeDuration, 0.0f, 1.0f);
            GameplayResumeElapsed += DeltaTime;
            if (Alpha < 1.0f)
            {
                FMinimalViewInfo View = GameplayResumeView.GetValue();
                if (Alpha > 0.0f)
                {
                    FMinimalViewInfo LiveView = GetCameraCacheView();
                    View.BlendViewInfo(LiveView, FMath::SmoothStep(0.0f, 1.0f, Alpha));
                }
                FillCameraCache(View);
            }
            else
            {
                GameplayResumeView.Reset();
            }
        }
        return;
    }

    AActor* Target = TargetActor.Get();
    if (!Target)
    {
        const FMinimalViewInfo& CurrentView = GetCameraCacheView();
        CompleteTransition(CurrentView.Location, CurrentView.Rotation);
        return;
    }

    TransitionElapsed += DeltaTime;
    const float Alpha = FMath::Clamp(TransitionElapsed / TransitionDuration, 0.0f, 1.0f);
    FMinimalViewInfo TargetView;
    Target->CalcCamera(DeltaTime, TargetView);

    if (Alpha < 1.0f)
    {
        const float BlendAlpha = PathFunc ? Alpha : FMath::SmoothStep(0.0f, 1.0f, Alpha);
        FMinimalViewInfo BlendedView = StartView;
        BlendedView.BlendViewInfo(TargetView, BlendAlpha);
        if (PathFunc)
        {
            BlendedView.Location = PathFunc(StartView.Location, TargetView.Location, ControlPos, Alpha);
        }
        else
        {
            const FVector FromStart = FMath::Lerp(StartView.Location, ControlPos, BlendAlpha);
            const FVector ToTarget = FMath::Lerp(ControlPos, TargetView.Location, BlendAlpha);
            BlendedView.Location = FMath::Lerp(FromStart, ToTarget, BlendAlpha);
        }

        ViewTarget.POV = BlendedView;
        FillCameraCache(ViewTarget.POV);
        return;
    }

    // The last blend frame uses the same camera rig as the first possessed frame.
    ViewTarget.POV = TargetView;
    FillCameraCache(ViewTarget.POV);

    FRotator ControlRotation = bKeepTransitionViewDirection ? StartView.Rotation : TargetView.Rotation;
    if (!bKeepTransitionViewDirection && TransitionSpringArm.IsValid() && TransitionSpringArm->bUsePawnControlRotation)
    {
        if (const APawn* TargetPawn = Cast<APawn>(Target))
        {
            ControlRotation = TargetPawn->GetViewRotation();
        }
    }

    CompleteTransition(TargetView.Location, ControlRotation);
}

void ARPGPlayerCameraManager::ActorCameraViewTransition(
    AActor* NewTargetActor, float Duration, FPathFunction PathFunction, FOnFinished OnFinished, bool bKeepViewDirection)
{
    if (bTransitionActive || !IsValid(NewTargetActor) || !IsValid(PCOwner))
    {
        return;
    }

    // Character handoff supersedes temporary scripted views without cancelling the possession callback.
    if (CameraControlOwner.IsValid()) { SetViewTarget(GetViewTarget()); }
    GameplayResumeView.Reset();

    TargetActor = NewTargetActor;
    StartView = GetCameraCacheView();
    TransitionDuration = FMath::Max(Duration, KINDA_SMALL_NUMBER);
    TransitionElapsed = 0.f;
    bTransitionActive = true;
	++TransitionRevision;
    bKeepTransitionViewDirection = bKeepViewDirection;
    PathFunc = MoveTemp(PathFunction);
    FinishCallback = MoveTemp(OnFinished);

    TransitionSpringArm = NewTargetActor->FindComponentByClass<URPGSpringArmComponent>();
    if (URPGSpringArmComponent* SpringArm = TransitionSpringArm.Get())
    {
        if (const APawn* OldPawn = PCOwner->GetPawn())
        {
            if (const URPGSpringArmComponent* OldSpringArm = OldPawn->FindComponentByClass<URPGSpringArmComponent>())
            {
                SpringArm->TargetArmLength = OldSpringArm->TargetArmLength;
            }
        }
        if (bKeepViewDirection)
        {
            SpringArm->SetTransitionControlRotation(StartView.Rotation);
        }
    }

    FMinimalViewInfo TargetView;
    NewTargetActor->CalcCamera(0.0f, TargetView);
    ControlPos = (StartView.Location + TargetView.Location) * 0.5f + FVector(0.0, 0.0, 200.0);
}

bool ARPGPlayerCameraManager::CancelActorCameraTransition(uint64 TransitionId)
{
	if (!TransitionId || TransitionId != GetActorCameraTransitionId()) { return false; }
	ResetTransition();
	return true;
}

void ARPGPlayerCameraManager::CompleteTransition(const FVector& Location, const FRotator& ControlRotation)
{
    FOnFinished Callback = MoveTemp(FinishCallback);
    ResetTransition();
    if (Callback)
    {
        Callback(Location, ControlRotation);
    }
}

void ARPGPlayerCameraManager::ResetTransition()
{
    if (URPGSpringArmComponent* SpringArm = TransitionSpringArm.Get())
    {
        SpringArm->SetTransitionControlRotation({});
    }
    TransitionSpringArm.Reset();
    TargetActor.Reset();
    PathFunc = nullptr;
    FinishCallback = nullptr;
    bTransitionActive = false;
}
