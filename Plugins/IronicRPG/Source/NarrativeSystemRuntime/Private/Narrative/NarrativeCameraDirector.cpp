// Copyright Ironic Studio. All Rights Reserved.

#include "Narrative/NarrativeCameraDirector.h"
#include "NarrativeSystemComponent.h"
#include "Narrative/Dialogue.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/RPGPlayerCameraManager.h"
#include "Components/SkeletalMeshComponent.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/Pawn.h"
#include "Engine/World.h"
#include "UObject/StrongObjectPtr.h"

UWorld* UNarrativeCameraDirector::GetWorld() const
{
	return Component.IsValid() ? Component->GetWorld() : nullptr;
}

void UNarrativeCameraDirector::Initialize(UNarrativeSystemComponent* InComponent, const FDialogueStartContext& Context, const UDialogueCameraProfile* Profile)
{
	Component = InComponent;
	Controller = InComponent ? Cast<APlayerController>(InComponent->GetOwner()) : nullptr;
	DefaultShot.Mode = EDialogueCameraMode::KeepCurrent;
	if (Profile)
	{
		DefaultShot = Profile->DefaultShot;
		BlendInTime = FMath::Max(0.0f, Profile->BlendInTime);
		BlendOutTime = FMath::Max(0.0f, Profile->BlendOutTime);
	}
	for (const auto& Binding : Context.CameraActors)
	{
		AActor* Actor = Binding.Value.Get();
		if (Binding.Key.IsValid() && IsValid(Actor) && !Actor->IsActorBeingDestroyed() && Actor->GetWorld() == GetWorld())
		{
			SceneCameras.Add(Binding.Key, Actor);
		}
	}
	TWeakObjectPtr<UNarrativeCameraDirector> WeakThis(this);
	TickHandle = FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([WeakThis](float DeltaTime)
	{
		TStrongObjectPtr<UNarrativeCameraDirector> Director(WeakThis.Get());
		return Director.IsValid() && Director->Update(DeltaTime);
	}));
}

bool UNarrativeCameraDirector::OwnsView() const
{
	const APlayerController* PC = Controller.Get();
	if (!PC || !PC->PlayerCameraManager || !ExpectedView.IsValid() || ExpectedView->IsActorBeingDestroyed()) { return false; }
	if (PC->GetViewTarget() != ExpectedView.Get() || PC->GetPawn() != OriginalPawn.Get()) { return false; }
	if (const auto* Manager = Cast<ARPGPlayerCameraManager>(PC->PlayerCameraManager)) { return Manager->OwnsCameraControl(this, ControlToken); }
	return true;
}

bool UNarrativeCameraDirector::AcquireControl()
{
	APlayerController* PC = Controller.Get();
	if (!PC || !PC->IsLocalController() || !PC->PlayerCameraManager || !GetWorld() || !GetWorld()->IsGameWorld()) { return false; }
	if (auto* Manager = Cast<ARPGPlayerCameraManager>(PC->PlayerCameraManager))
	{
		ControlToken = Manager->AcquireCameraControl(this);
		if (!ControlToken) { LastDiagnostic = TEXT("Camera control is busy, including an active character transition."); return false; }
	}
	return true;
}

void UNarrativeCameraDirector::ReleaseControl()
{
	if (APlayerController* PC = Controller.Get())
	{
		if (auto* Manager = Cast<ARPGPlayerCameraManager>(PC->PlayerCameraManager)) { Manager->ReleaseCameraControl(this, ControlToken); }
	}
	ControlToken = 0;
}

void UNarrativeCameraDirector::SetView(AActor* Target, float BlendTime, bool bLockOutgoing)
{
	FViewTargetTransitionParams Params;
	Params.BlendTime = FMath::IsFinite(BlendTime) ? FMath::Max(0.0f, BlendTime) : 0.0f;
	Params.bLockOutgoing = bLockOutgoing;
	SetView(Target, Params);
}

void UNarrativeCameraDirector::SetView(AActor* Target, const FViewTargetTransitionParams& Params)
{
	APlayerController* PC = Controller.Get();
	if (!PC || !PC->PlayerCameraManager) { return; }
	if (auto* Manager = Cast<ARPGPlayerCameraManager>(PC->PlayerCameraManager))
	{
		if (!Manager->SetControlledViewTarget(this, ControlToken, Target, Params)) { bRevoked = true; return; }
	}
	else { PC->PlayerCameraManager->SetViewTarget(Target, Params); }
	ExpectedView = Target;
	bHasView = true;
}

AActor* UNarrativeCameraDirector::ResolveTarget(const FDialogueCameraShot& Shot) const
{
	UNarrativeSystemComponent* Playback = Component.Get();
	if (!Playback) { return nullptr; }
	switch (Shot.Target)
	{
	case EDialogueCameraTarget::Player:
		return Playback->GetActiveDialogue() ? Playback->GetActiveDialogue()->GetPlayerActor() : nullptr;
	case EDialogueCameraTarget::Speaker: return Playback->GetSpeakerActor(Shot.SpeakerGuid);
	default: return Playback->GetCurrentSpeakerActor();
	}
}

bool UNarrativeCameraDirector::CalculateActorShot_Implementation(AActor* Target, const FDialogueCameraShot& Shot, FTransform& Transform, float& FieldOfView) const
{
	if (!IsValid(Target) || Target->IsActorBeingDestroyed() || Target->GetWorld() != GetWorld()) { return false; }
	FVector Origin, Extent;
	Target->GetActorBounds(true, Origin, Extent);
	FVector Aim = Origin + FVector(0, 0, Extent.Z * 0.65f);
	if (USkeletalMeshComponent* Mesh = Target->FindComponentByClass<USkeletalMeshComponent>(); Mesh && !Shot.LookAtSocket.IsNone() && Mesh->DoesSocketExist(Shot.LookAtSocket))
	{
		Aim = Mesh->GetSocketLocation(Shot.LookAtSocket);
	}
	const FRotator Yaw(0, Target->GetActorRotation().Yaw, 0);
	Aim += Yaw.RotateVector(Shot.LookAtOffset);
	const FVector Position = Aim + Yaw.RotateVector(Shot.CameraOffset);
	if (Position.ContainsNaN() || Aim.ContainsNaN() || Position.Equals(Aim) || !FMath::IsFinite(Shot.FieldOfView)) { return false; }
	Transform = FTransform((Aim - Position).Rotation(), Position);
	FieldOfView = FMath::Clamp(Shot.FieldOfView, 5.0f, 170.0f);
	return true;
}

bool UNarrativeCameraDirector::UpdateActorCamera(AActor* Target, const FDialogueCameraShot& Shot)
{
	FTransform Transform;
	float FOV = 60.0f;
	if (!CalculateActorShot(Target, Shot, Transform, FOV) || Transform.ContainsNaN() || !FMath::IsFinite(FOV) || bEnded || bRevoked) { return false; }
	if (!ActorCamera.IsValid())
	{
		if (!GetWorld()) { return false; }
		FActorSpawnParameters Params;
		Params.ObjectFlags |= RF_Transient;
		ActorCamera = GetWorld()->SpawnActor<ACameraActor>(Params);
		if (!ActorCamera.IsValid()) { return false; }
		ActorCamera->SetActorEnableCollision(false);
		ActorCamera->SetReplicates(false);
	}
	ActorCamera->SetActorTransform(Transform);
	ActorCamera->GetCameraComponent()->SetFieldOfView(FMath::Clamp(FOV, 5.0f, 170.0f));
	return true;
}

bool UNarrativeCameraDirector::RequestsCameraChange(const FDialogueCameraShot& Requested) const
{
	const EDialogueCameraMode Mode = Requested.Mode == EDialogueCameraMode::Default ? DefaultShot.Mode : Requested.Mode;
	return Mode == EDialogueCameraMode::SceneCamera || Mode == EDialogueCameraMode::Actor;
}

bool UNarrativeCameraDirector::ApplyShot(const FDialogueCameraShot& Requested, ACameraActor* BlendSource, const FViewTargetTransitionParams* Transition)
{
	if (bEnded || bRevoked || bSuspended) { return false; }
	if (bHasView && !OwnsView()) { bRevoked = true; ReleaseControl(); return false; }
	const FDialogueCameraShot Shot = Requested.Mode == EDialogueCameraMode::Default ? DefaultShot : Requested;
	if (!RequestsCameraChange(Requested)) { return false; }
	const float RequestedBlend = Shot.bUseBlend ? (Shot.bOverrideBlendTime ? Shot.BlendTime : BlendInTime) : 0.0f;
	const float BlendDuration = Transition ? Transition->BlendTime : FMath::IsFinite(RequestedBlend) ? FMath::Max(0.0f, RequestedBlend) : 0.0f;
	AActor* View = nullptr;
	AActor* Target = nullptr;
	ACameraActor* ReplacedCamera = nullptr;
	if (Shot.Mode == EDialogueCameraMode::SceneCamera)
	{
		const TWeakObjectPtr<AActor>* Binding = SceneCameras.Find(Shot.CameraTag);
		View = Binding ? Binding->Get() : nullptr;
		bool bHasCamera = false;
		if (IsValid(View) && !View->IsActorBeingDestroyed() && View->GetWorld() == GetWorld())
		{
			TInlineComponentArray<UCameraComponent*> Cameras(View);
			for (const UCameraComponent* Camera : Cameras) { bHasCamera |= Camera->IsActive(); }
		}
		if (!bHasCamera) { LastDiagnostic = TEXT("Scene camera is missing, unloaded or has no active CameraComponent."); return false; }
	}
	else
	{
		Target = ResolveTarget(Shot);
		if (!IsValid(Target)) { LastDiagnostic = TEXT("Camera target is not bound or no longer available."); return false; }
	}
	if (!AcquireControl()) { return false; }
	if (!bHasView)
	{
		OriginalView = Controller->GetViewTarget();
		OriginalPawn = Controller->GetPawn();
	}
	if (Shot.Mode == EDialogueCameraMode::Actor)
	{
		ACameraActor* Previous = ActorCamera.Get();
		if (Previous && (Target != TrackedActor.Get() || ExpectedView.Get() != Previous ||
			!FDialogueCameraShot::StaticStruct()->CompareScriptStruct(&Shot, &ActiveShot, 0))) { ActorCamera.Reset(); }
		if (!UpdateActorCamera(Target, Shot))
		{
			ActorCamera = Previous;
			if (!bHasView) { ReleaseControl(); }
			LastDiagnostic = TEXT("Actor camera calculation failed.");
			return false;
		}
		View = ActorCamera.Get();
		if (IsValid(Previous) && Previous != View)
		{
			ReplacedCamera = Previous;
		}
	}
	ActiveShot = Shot;
	TrackedActor = Target;
	LastDiagnostic.Reset();
	if (BlendSource && BlendDuration > 0.0f)
	{
		SetView(BlendSource, 0.0f);
		if (Transition) { SetView(View, *Transition); }
		else { SetView(View, BlendDuration, false); }
		BlendSource->SetLifeSpan(BlendDuration + 0.1f);
	}
	else if (Transition) { SetView(View, 0.0f); }
	else if (ExpectedView.Get() != View) { SetView(View, BlendDuration); }
	if (IsValid(ReplacedCamera))
	{
		if (BlendDuration > 0.0f) { ReplacedCamera->SetLifeSpan(BlendDuration + 0.1f); }
		else { ReplacedCamera->Destroy(); }
	}
	if (Shot.Mode == EDialogueCameraMode::SceneCamera) { RetireCamera(BlendDuration); }
	return true;
}

bool UNarrativeCameraDirector::Update(float DeltaTime)
{
	if (bEnded || !Component.IsValid() || !Controller.IsValid()) { return false; }
	if (bSuspended || bRevoked || !bHasView) { return true; }
	if (!OwnsView()) { bRevoked = true; ReleaseControl(); return true; }
	if (ActiveShot.Mode == EDialogueCameraMode::Actor && ActiveShot.bTrackActor)
	{
		if (!UpdateActorCamera(TrackedActor.Get(), ActiveShot)) { LastDiagnostic = TEXT("Camera target disappeared; holding the last camera pose."); }
	}
	return true;
}

void UNarrativeCameraDirector::SuspendForCutscene()
{
	if (bEnded || bRevoked || bSuspended) { return; }
	if (bHasView && !OwnsView()) { bRevoked = true; }
	bSuspended = true;
	ReleaseControl();
}

void UNarrativeCameraDirector::ResumeAfterCutscene(bool bResetView)
{
	if (!bSuspended || bEnded) { return; }
	bSuspended = false;
	if (bResetView)
	{
		bHasView = false;
		ExpectedView.Reset();
		TrackedActor.Reset();
		RetireCamera(0.0f);
		return;
	}
	if (!bHasView || bRevoked) { return; }
	if (!Controller.IsValid() || Controller->GetPawn() != OriginalPawn.Get() || Controller->GetViewTarget() != ExpectedView.Get() || !AcquireControl())
	{
		bRevoked = true;
	}
}

void UNarrativeCameraDirector::RetireCamera(float Delay)
{
	if (ActorCamera.IsValid() && !ActorCamera->IsActorBeingDestroyed())
	{
		if (Delay > 0.0f) { ActorCamera->SetLifeSpan(Delay + 0.1f); }
		else { ActorCamera->Destroy(); }
	}
	ActorCamera.Reset();
}

void UNarrativeCameraDirector::End(bool bRestoreView)
{
	if (bEnded) { return; }
	const bool bCanRestore = !bRevoked && !bSuspended && OwnsView();
	bEnded = true;
	FTSTicker::GetCoreTicker().RemoveTicker(TickHandle);
	TickHandle.Reset();
	float RetirementDelay = 0.0f;
	if (bRestoreView && bCanRestore && GetWorld() && !GetWorld()->bIsTearingDown)
	{
		AActor* Restore = OriginalView.Get();
		if (!IsValid(Restore) || Restore->IsActorBeingDestroyed()) { Restore = Controller->GetPawn(); }
		if (IsValid(Restore) && Restore->GetWorld() == GetWorld())
		{
			RetirementDelay = ActiveShot.bUseBlend && FMath::IsFinite(BlendOutTime) ? FMath::Max(0.0f, BlendOutTime) : 0.0f;
			SetView(Restore, RetirementDelay);
		}
	}
	ReleaseControl();
	RetireCamera(RetirementDelay);
	SceneCameras.Reset();
}

void UNarrativeCameraDirector::BeginDestroy()
{
	End(false);
	Super::BeginDestroy();
}
