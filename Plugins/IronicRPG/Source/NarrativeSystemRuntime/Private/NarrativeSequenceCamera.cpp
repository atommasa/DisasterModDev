// Copyright Ironic Studio. All Rights Reserved.

#include "NarrativeSystemComponent.h"
#include "NarrativeSequenceCallbacks.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Camera/RPGPlayerCameraManager.h"
#include "Camera/RPGSpringArmComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "LevelSequence.h"
#include "LevelSequencePlayer.h"
#include "Narrative/NarrativeCameraDirector.h"
#include "Narrative/Sequence/NarrativeSequenceCameraBlend.h"
#include "NarrativeRuntimeGraph.h"

namespace
{
	void ResetGameplayCamera(APlayerController& Controller, APawn& Pawn)
	{
		if (auto* Arm = Pawn.FindComponentByClass<URPGSpringArmComponent>()) { Arm->ResetGameplayCamera(Controller); }
		else { Controller.SetControlRotation(FRotator(0.0, Pawn.GetActorRotation().Yaw, 0.0)); }
	}

	ACameraActor* CreateExitCamera(UWorld& World, const FMinimalViewInfo& POV)
	{
		FActorSpawnParameters Params;
		Params.ObjectFlags |= RF_Transient;
		auto* Actor = World.SpawnActor<ACameraActor>(POV.Location, POV.Rotation, Params);
		if (!Actor) { return nullptr; }
		auto* Camera = Actor->GetCameraComponent();
		Camera->SetFieldOfView(POV.FOV);
		Camera->SetProjectionMode(POV.ProjectionMode);
		Camera->SetOrthoWidth(POV.OrthoWidth);
		Camera->SetAspectRatio(POV.AspectRatio);
		Camera->SetConstraintAspectRatio(POV.bConstrainAspectRatio);
		Camera->PostProcessSettings = POV.PostProcessSettings;
		Camera->SetPostProcessBlendWeight(POV.PostProcessBlendWeight);
		// Retire the snapshot even if another camera request supersedes the blend.
		Actor->SetLifeSpan(0.1f);
		return Actor;
	}
}

FViewTargetTransitionParams UNarrativeSequenceCameraBlend::GetTransitionParams() const
{
	FViewTargetTransitionParams Params;
	Params.BlendTime = FMath::IsFinite(Duration) ? FMath::Max(0.0f, Duration) : 0.0f;
	if (BlendCurve >= VTBlend_Linear && BlendCurve <= VTBlend_EaseInOut) { Params.BlendFunction = BlendCurve; }
	if (FMath::IsFinite(BlendExponent)) { Params.BlendExp = FMath::Max(0.01f, BlendExponent); }
	return Params;
}

void UNarrativeSystemComponent::CaptureSequenceExitCamera(ULevelSequencePlayer& Player)
{
	const auto* Info = SequenceOwnerNode.IsValid() ? Cast<UNarrativeCutsceneNodeInfo>(SequenceOwnerNode->NodeInfo) : nullptr;
	if (!Info || Info->ExitCameraTarget == EDialogueSequenceExitCamera::SequenceDefault) { return; }
	auto* Camera = Player.GetActiveCameraComponent();
	auto* Controller = Cast<APlayerController>(GetOwner());
	auto* Manager = Controller ? Controller->PlayerCameraManager.Get() : nullptr;
	APawn* Pawn = Controller ? Controller->GetPawn() : nullptr;
	// Native Camera Cut ease-out starts before OnFinished. Prepare its live destination before the camera manager blends this frame.
	if (Info->ExitCameraTarget == EDialogueSequenceExitCamera::Gameplay && Pawn && Controller->IsLocalController() &&
		Manager && Manager->BlendTimeToGo > 0.0f &&
		Manager->PendingViewTarget.Target == Pawn && SequenceEntryView == Pawn &&
		Manager->ViewTarget.Target == SequenceExitView.Get() && SequenceExitView.IsValid())
	{
		ResetGameplayCamera(*Controller, *Pawn);
		if (SequenceCallbacks) { SequenceCallbacks->NativeGameplayBlendTarget = Pawn; }
	}
	if (!Camera || !Controller || Controller->GetViewTarget() != Camera->GetOwner()) { return; }
	if (SequenceCallbacks && SequenceCallbacks->NativeGameplayBlendTarget.Get() != Camera->GetOwner())
	{
		SequenceCallbacks->NativeGameplayBlendTarget.Reset();
	}
	FMinimalViewInfo POV;
	Camera->GetCameraView(0.0f, POV);
	SequenceExitView = Camera->GetOwner();
	SequenceExitPOV = MoveTemp(POV);
}

void UNarrativeSystemComponent::HandoffSequenceCamera(const UNarrativeCutsceneNodeInfo* Info, AActor* EntryView,
	AActor* ExitView, const TOptional<FMinimalViewInfo>& ExitPOV)
{
	TStrongObjectPtr<UNarrativeCameraDirector> Director(CameraDirector);
	auto* Controller = Cast<APlayerController>(GetOwner());
	UWorld* World = GetWorld();
	auto* Manager = Controller ? Controller->PlayerCameraManager.Get() : nullptr;
	const auto* Current = Manager ? Manager->GetViewTarget() : nullptr;
	APawn* Pawn = Controller ? Controller->GetPawn() : nullptr;
	if (!Info || Info->ExitCameraTarget == EDialogueSequenceExitCamera::SequenceDefault || !ExitPOV.IsSet() ||
		!Controller || !Controller->IsLocalController() || !Manager || !World || World->bIsTearingDown ||
		(Current != EntryView && Current != ExitView && (IsValid(EntryView) || Current != Pawn)))
	{
		if (Director) { Director->ResumeAfterCutscene(); }
		return;
	}

	const auto* Blend = Info->Cutscene ? Info->Cutscene->GetAssetUserData<UNarrativeSequenceCameraBlend>() : nullptr;
	const FViewTargetTransitionParams Transition = Blend ? Blend->GetTransitionParams() : FViewTargetTransitionParams();
	if (Info->ExitCameraTarget == EDialogueSequenceExitCamera::DialogueShot)
	{
		if (!Director) { return; }
		Director->ResumeAfterCutscene();
		ACameraActor* Snapshot = Transition.BlendTime > 0.0f ? CreateExitCamera(*World, ExitPOV.GetValue()) : nullptr;
		FDialogueCameraShot Shot = Info->ExitCameraShot;
		Shot.bUseBlend = false;
		Shot.bOverrideBlendTime = false;
		Shot.BlendTime = FDialogueCameraShot().BlendTime;
		if (!Director->ApplyShot(Shot, Snapshot, &Transition) && Snapshot) { Snapshot->Destroy(); }
		return;
	}

	const bool bGameplay = Info->ExitCameraTarget == EDialogueSequenceExitCamera::Gameplay;
	AActor* Target = !bGameplay && IsValid(EntryView) ? EntryView : Pawn;
	if (!IsValid(Target) || Target->IsActorBeingDestroyed() || Target->GetWorld() != World)
	{
		if (Director) { Director->ResumeAfterCutscene(); }
		return;
	}

	auto* RPGManager = Cast<ARPGPlayerCameraManager>(Manager);
	const uint64 Token = RPGManager ? RPGManager->AcquireCameraControl(this) : 0;
	bool bHandedOff = false;
	if (!RPGManager || Token)
	{
		const auto SetView = [&](AActor* View, const FViewTargetTransitionParams& Params)
		{
			if (RPGManager) { return RPGManager->SetControlledViewTarget(this, Token, View, Params); }
			Manager->SetViewTarget(View, Params);
			return true;
		};
		FViewTargetTransitionParams Params;
		if (bGameplay)
		{
			ResetGameplayCamera(*Controller, *Pawn);
		}
		if (Transition.BlendTime > 0.0f)
		{
			if (auto* Snapshot = CreateExitCamera(*World, ExitPOV.GetValue()))
			{
				if (SetView(Snapshot, {}))
				{
					Params = Transition;
					Snapshot->SetLifeSpan(Params.BlendTime + 0.1f);
				}
			}
		}
		bHandedOff = SetView(Target, Params);
		if (RPGManager) { RPGManager->ReleaseCameraControl(this, Token); }
	}
	if (Director) { Director->ResumeAfterCutscene(bGameplay && bHandedOff); }
}
