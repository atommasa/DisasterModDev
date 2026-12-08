// Copyright Ironic Studio. All Rights Reserved.
#include "Controllers/RPGPlayerController.h"
#include "Characters/CharacterControlComponent.h"
#include "Abilities/RPGAbilitySystemComponent.h"
#include "CoreGlobals.h"
#include "Targeting/CombatTargetingLibrary.h"
#include "Targeting/CombatTargetingProfile.h"
#include "Characters/CombatActorValidation.h"
#include "Camera/PlayerCameraManager.h"
#include "Engine/LocalPlayer.h"
#include "Engine/GameViewportClient.h"
#include "Engine/World.h"
#include "SceneView.h"

bool ARPGPlayerController::CaptureTargetingView(FCombatTargetView& View) const
{
	View = FCombatTargetView();
	const ULocalPlayer* Local = GetLocalPlayer();
	if (!IsLocalController() || !Local || !Local->ViewportClient || !Local->ViewportClient->Viewport
		|| !PlayerCameraManager || PlayerCameraManager->GetCameraCacheTime() <= 0.0f
		|| PlayerCameraManager->GetCameraCacheView().ProjectionMode != ECameraProjectionMode::Perspective) { return false; }
	// LocalPlayer projection uses the final camera POV, constrained rect, FOV and aspect-axis policy.
	FSceneViewProjectionData Data;
	if (!Local->GetProjectionData(Local->ViewportClient->Viewport, Data)) { return false; }
	const FIntRect Rect = Data.GetConstrainedViewRect();
	if (Rect.Width() <= 0 || Rect.Height() <= 0) { return false; }
	View.Origin = Data.ViewOrigin;
	View.ViewProjection = Data.ComputeViewProjectionMatrix();
	View.AspectRatio = static_cast<float>(Rect.Width()) / Rect.Height();
	View.bValid = !View.Origin.ContainsNaN() && !View.ViewProjection.ContainsNaN();
	return View.bValid;
}

void ARPGPlayerController::ResetSoftTargeting()
{
	SoftTargetCandidate.Reset();
	SoftTargetingProfile.Reset();
	SoftTargetingPawn.Reset();
	NextSoftTargetUpdate = 0.0;
	MoveIntentSuppressedFrame = GFrameCounter;
}

AActor* ARPGPlayerController::GetSoftTargetCandidate() const
{
	if (!bEnablePlayerSoftTargeting || !SoftTargetingProfile.IsValid() || SoftTargetingPawn.Get() != GetPawn()
		|| !UE::IronicRPG::Combat::IsActorAvailable(GetPawn())
		|| !UE::IronicRPG::Combat::IsActorAvailable(SoftTargetCandidate.Get())) { return nullptr; }
	return SoftTargetCandidate.Get();
}

bool ARPGPlayerController::BuildPlayerTargetingContext(FCombatTargetingContext& Context)
{
	if (!bEnablePlayerSoftTargeting)
	{
		ResetSoftTargeting();
		Context.bUsePlayerView = false;
		Context.View = FCombatTargetView();
		Context.MoveIntentDirection = FVector::ZeroVector;
		return false;
	}
	if (SoftTargetingPawn.Get() != GetPawn()) { ResetSoftTargeting(); SoftTargetingPawn = GetPawn(); }
	Context.bUsePlayerView = true;
	Context.View = FCombatTargetView();
	Context.PlayerSettings = SoftTargetingSettings;
	Context.MoveIntentDirection = GetTargetingMoveDirection();
	Context.PreferredTarget = nullptr;
	Context.PreferredPolicy = ECombatTargetPreference::None;
	CaptureTargetingView(Context.View);
	return true;
}

void ARPGPlayerController::RecordSoftTargetSelection(const UCombatTargetingProfile* Profile, AActor* Candidate)
{
	if (!bEnablePlayerSoftTargeting || !UE::IronicRPG::Combat::IsActorAvailable(GetPawn())) { ResetSoftTargeting(); return; }
	SoftTargetingPawn = GetPawn();
	SoftTargetingProfile = Profile;
	SoftTargetCandidate = Candidate;
	NextSoftTargetUpdate = GetWorld()->GetTimeSeconds() + SoftTargetingSettings.UpdateInterval;
}

void ARPGPlayerController::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	if (!bEnablePlayerSoftTargeting || !IsLocalController() || !UE::IronicRPG::Combat::IsActorAvailable(GetPawn()))
	{
		ResetSoftTargeting();
		return;
	}
	if (SoftTargetingPawn.Get() != GetPawn()) { ResetSoftTargeting(); return; }
	const UCombatTargetingProfile* Profile = SoftTargetingProfile.Get();
	if (Profile && GetWorld()->GetTimeSeconds() >= NextSoftTargetUpdate)
	{
		FCombatTargetingContext Context;
		Context.SourceActor = GetPawn();
		Context.QueryOrigin = GetPawn()->GetActorLocation();
		Context.AimDirection = GetPawn()->GetActorForwardVector();
		Context.CandidateSource = ECombatCandidateSource::NearbyOverlap;
		BuildPlayerTargetingContext(Context);
		const auto Result = UCombatTargetingLibrary::QueryTargets(Profile, Context);
		RecordSoftTargetSelection(Profile, Result.Candidates.IsEmpty() ? nullptr : Result.Candidates[0].Actor.Get());
	}
}

FVector ARPGPlayerController::GetTargetingMoveDirection() const
{
	if (!bEnablePlayerSoftTargeting || !SoftTargetingSettings.bUseMoveInputBias || MoveIntentSuppressedFrame == GFrameCounter
		|| !UE::IronicRPG::Combat::IsActorAvailable(GetPawn())) { return FVector::ZeroVector; }
	const auto* Control = FindComponentByClass<UCharacterControlComponent>();
	return Control ? Control->GetMoveIntentDirection(SoftTargetingSettings.InputDeadZone) : FVector::ZeroVector;
}

void ARPGPlayerController::FlushPressedKeys()
{
	ClearInputState(true);
}

void ARPGPlayerController::ClearInputState(bool bFlushEnginePressedKeys, bool bPreserveHeldMovement)
{
	if (!bPreserveHeldMovement) { PendingHeldMovementKeys.Reset(); }
	if (APawn* InputPawn = GetPawn())
	{
		if (auto* ASC = InputPawn->FindComponentByClass<URPGAbilitySystemComponent>()) { ASC->CancelAllInputEvents(); }
	}
	if (bFlushEnginePressedKeys) { Super::FlushPressedKeys(); }
	ResetSoftTargeting();
}
