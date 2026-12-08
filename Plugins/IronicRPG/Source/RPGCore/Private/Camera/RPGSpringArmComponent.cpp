// Copyright Ironic Studio. All Rights Reserved.


#include "Camera/RPGSpringArmComponent.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/KismetSystemLibrary.h"

FRotator URPGSpringArmComponent::GetDesiredRotation() const
{
    if (bSolvingWithTransitionRotation && TransitionControlRotation.IsSet())
    {
        return TransitionControlRotation.GetValue();
    }
    return Super::GetDesiredRotation();
}

void URPGSpringArmComponent::SetTransitionControlRotation(TOptional<FRotator> Rotation)
{
    TransitionControlRotation = MoveTemp(Rotation);
    if (TransitionControlRotation.IsSet())
    {
        UpdateDesiredArmLocation(bDoCollisionTest, bEnableCameraLag, bEnableCameraRotationLag, 0.0f);
    }
}

void URPGSpringArmComponent::UpdateDesiredArmLocation(bool bDoTrace, bool bDoLocationLag, bool bDoRotationLag, float DeltaTime)
{
    {
        const bool bUsePawnRotation = bUsePawnControlRotation;
        const bool bPreviewRotation = bUsePawnRotation && TransitionControlRotation.IsSet();
        TGuardValue<bool> PreviewRotationGuard(bSolvingWithTransitionRotation, bPreviewRotation);
        // GetTargetRotation uses GetDesiredRotation when the pawn-view lookup is disabled.
        bUsePawnControlRotation = bUsePawnRotation && !bPreviewRotation;
        Super::UpdateDesiredArmLocation(false, bDoLocationLag, bDoRotationLag, DeltaTime);
        bUsePawnControlRotation = bUsePawnRotation;
    }

    FVector DesiredLoc = GetSocketLocation(SocketName);

    if (CurrentEndLocation.IsZero())
    {
        CurrentEndLocation = DesiredLoc;
    }

    if (bDoTrace)
    {
        FVector StartLoc = GetComponentLocation() + TargetOffset;
        FVector EndLoc = DesiredLoc;
        FVector ArmDir = (EndLoc - StartLoc).GetSafeNormal();

        FHitResult HitResult;
        bool bHit = UKismetSystemLibrary::SphereTraceSingle(
            GetWorld(),
            StartLoc,
            EndLoc,
            ProbeSize,
            ETraceTypeQuery::TraceTypeQuery1,
            false,
            {},
            EDrawDebugTrace::None,
            HitResult,
            true
        );

        FVector TargetLoc = DesiredLoc;
        if (bHit)
        {
            CurrentEndLocation = HitResult.ImpactPoint + HitResult.ImpactNormal * ProbeSize;
        }
        else
        {
            float CurrentLength = FVector::Dist(StartLoc, CurrentEndLocation);
            float TargetLength = FVector::Dist(StartLoc, TargetLoc);

            CurrentLength = FMath::FInterpTo(CurrentLength, TargetLength, DeltaTime, CollisionSpeed);

            CurrentEndLocation = StartLoc + ArmDir * CurrentLength;
        }

        FTransform WorldCamTM(GetComponentRotation(), CurrentEndLocation);
        FTransform RelCamTM = WorldCamTM.GetRelativeTransform(GetComponentTransform());

        RelativeSocketLocation = RelCamTM.GetLocation();
        UpdateChildTransforms();
    }
}

void URPGSpringArmComponent::CameraZoom(float Scale)
{
    TargetArmLength = FMath::Clamp(TargetArmLength + Scale * ZoomRate, MinZoomLength, MaxZoomLength);
}

void URPGSpringArmComponent::ResetGameplayCamera(APlayerController& Controller)
{
	const auto* Defaults = CastChecked<URPGSpringArmComponent>(GetArchetype());
	const FRotator Offset = Defaults->GetRelativeRotation();
	const double PawnYaw = GetOwner()->GetActorRotation().Yaw;
	Controller.SetControlRotation(FRotator(Offset.Pitch, PawnYaw + Offset.Yaw, Offset.Roll).GetNormalized());
	TargetArmLength = Defaults->TargetArmLength;
	CurrentEndLocation = FVector::ZeroVector;
	UpdateDesiredArmLocation(bDoCollisionTest, false, false, 0.0f);
}

