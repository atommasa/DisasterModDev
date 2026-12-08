// Copyright Ironic Studio. All Rights Reserved.

#include "RPGAISubsystem.h"

#include "Camera/RPGPlayerCameraManager.h"
#include "CharacterSubsystem.h"
#include "Characters/BaseCharacter.h"
#include "Characters/CharacterControlComponent.h"
#include "Characters/CombatSignalSubsystem.h"
#include "Characters/Components/CombatComponent.h"
#include "Components/MeshComponent.h"
#include "Controllers/RPGPlayerController.h"
#include "Engine/GameInstance.h"
#include "PartyFollow/PartyCollaborationComponent.h"
#include "TimerManager.h"

struct FDownedPartySwitch
{
	TWeakObjectPtr<ARPGPlayerController> Controller;
	TWeakObjectPtr<ABaseCharacter> Source;
	TWeakObjectPtr<ABaseCharacter> Target;
	TWeakObjectPtr<UCharacterControlComponent> Input;
	FGuid DeathId;
	FGuid CombatRequestId;
	uint64 CameraTransitionId = 0;
	bool bCombat = false;
	bool bCommitting = false;
	bool bUseCurrentPosition = false;
};

namespace
{
	constexpr float RetryInterval = 0.10f;
	const FName SwitchOpacity(TEXT("CombatPartySwitchOpacity"));

	UCharacterSubsystem* GetCharacters(UWorld* World)
	{
		UGameInstance* Game = World ? World->GetGameInstance() : nullptr;
		return Game ? Game->GetSubsystem<UCharacterSubsystem>() : nullptr;
	}

	UPartyCollaborationComponent* GetPartyCollaboration(ABaseCharacter* Character)
	{
		return Character ? Character->FindComponentByClass<UPartyCollaborationComponent>() : nullptr;
	}

	bool CanAdvanceDownedSwitch(const ARPGPlayerController& Controller)
	{
		return !Controller.IsExclusiveControlActive() && EnumHasAnyFlags(Controller.GetControlMode(), ERPGControlMode::Gameplay);
	}
}

void URPGAISubsystem::OnPartyMemberDeathRequested(AActor* Actor, FGuid DeathId, const FCombatParticipationInfo& Participation)
{
	UCharacterSubsystem* Characters = GetCharacters(GetWorld());
	auto* Source = Cast<ABaseCharacter>(Actor);
	if (!Characters || !IsValid(Source) || !Source->CombatComponent ||
		!Source->IsCharacterDataInitialized() || !Characters->IsCommittedPartyInstance(Source)) { return; }

	Source->CombatComponent->HoldDeathPosition(DeathId);
	if (auto* Follow = GetPartyCollaboration(Source)) { Follow->DisablePartyFollow(); }
	if (!IsValid(Source) || Source->IsActorBeingDestroyed() || Source->CombatComponent->GetDeathPresentationId() != DeathId ||
		!Source->CombatComponent->IsCharacterDown()) { return; }
	auto* Controller = Cast<ARPGPlayerController>(Source->GetController());
	if (!Controller || !Controller->HasAuthority() || !Controller->IsLocalController() || Controller->GetPawn() != Source ||
		Characters->GetPlayerCharacter() != Source || Controller->IsExclusiveControlActive()) { return; }

	CancelDownedPartySwitch();
	Characters->CancelPartySwitchCamera(*Controller, *Source);
	const TSharedRef<FDownedPartySwitch> Request = MakeShared<FDownedPartySwitch>();
	Request->Controller = Controller;
	Request->Source = Source;
	Request->DeathId = DeathId;
	Request->bCombat = Participation.bReady && (Participation.bInCombatGroup || Participation.bPartyInCombat);
	DownedPartySwitch = Request;
	if (auto* Input = Controller->FindComponentByClass<UCharacterControlComponent>(); Input && Input->TrySuppressGameplayInput(this, DeathId))
	{
		Request->Input = Input;
	}
	QueueDownedPartySwitch();
}

void URPGAISubsystem::OnPartyMemberReviveCompleted(AActor* Actor)
{
	UCharacterSubsystem* Characters = GetCharacters(GetWorld());
	if (Characters && Characters->IsCommittedPartyInstance(Cast<ABaseCharacter>(Actor)))
	{
		ConfigurePartyFollow(Characters->GetPlayerCharacter(), false);
		if (DownedPartySwitch) { QueueDownedPartySwitch(); }
	}
}

void URPGAISubsystem::QueueDownedPartySwitch(float Delay)
{
	UWorld* World = GetWorld();
	if (!World || World->bIsTearingDown) { return; }
	FTimerManager& Timers = World->GetTimerManager();
	Timers.ClearTimer(DownedPartySwitchTimer);
	if (Delay > 0.0f) { Timers.SetTimer(DownedPartySwitchTimer, this, &ThisClass::AdvanceDownedPartySwitch, Delay, false); }
	else { DownedPartySwitchTimer = Timers.SetTimerForNextTick(FTimerDelegate::CreateUObject(this, &ThisClass::AdvanceDownedPartySwitch)); }
}

void URPGAISubsystem::CancelDownedPartySwitch()
{
	const TSharedPtr<FDownedPartySwitch> Request = MoveTemp(DownedPartySwitch);
	if (!Request) { return; }
	if (UWorld* World = GetWorld()) { World->GetTimerManager().ClearTimer(DownedPartySwitchTimer); }
	if (auto* Follow = GetPartyCollaboration(Request->Source.Get()); Follow && Request->CombatRequestId.IsValid())
	{
		Follow->CancelCombatPartySwitch(Request->CombatRequestId);
	}
	if (ARPGPlayerController* Controller = Request->Controller.Get())
	{
		if (auto* Camera = Cast<ARPGPlayerCameraManager>(Controller->PlayerCameraManager))
		{
			Camera->CancelActorCameraTransition(Request->CameraTransitionId);
		}
	}
	if (auto* Input = Request->Input.Get()) { Input->ReleaseGameplayInputSuppression(this, Request->DeathId); }
}

void URPGAISubsystem::CancelDownedSwitchAfterOtherPossession(const ABaseCharacter* NewCharacter)
{
	if (DownedPartySwitch && !DownedPartySwitch->bCommitting && NewCharacter && NewCharacter != DownedPartySwitch->Source.Get())
	{
		CancelDownedPartySwitch();
	}
}

void URPGAISubsystem::AdvanceDownedPartySwitch()
{
	const TSharedPtr<FDownedPartySwitch> Request = DownedPartySwitch;
	if (!Request) { return; }
	UWorld* World = GetWorld();
	UCharacterSubsystem* Characters = GetCharacters(World);
	ARPGPlayerController* Controller = Request->Controller.Get();
	ABaseCharacter* Source = Request->Source.Get();
	if (!World || World->bIsTearingDown || World->IsInSeamlessTravel() || !Characters ||
		!Controller || Controller->GetWorld() != World || Controller->IsExclusiveControlActive() || !Source || !Source->CombatComponent ||
		(Controller->GetPawn() && Controller->GetPawn() != Source) || Source->CombatComponent->GetDeathPresentationId() != Request->DeathId)
	{
		CancelDownedPartySwitch();
		return;
	}
	if (Characters->IsPartyUpdateInProgress() || !CanAdvanceDownedSwitch(*Controller))
	{
		QueueDownedPartySwitch(RetryInterval);
		return;
	}
	if (Characters->GetPlayerCharacter() != Source || !Characters->IsCommittedPartyInstance(Source))
	{
		CancelDownedPartySwitch();
		return;
	}
	if (!Source->CombatComponent->IsCharacterDown() && !Source->CombatComponent->IsCharacterReviving())
	{
		if (!Controller->GetPawn())
		{
			TGuardValue<bool> Committing(Request->bCommitting, true);
			Characters->TryCommitPartyPossession(*Controller, Source->GetInstanceId(), Controller->GetControlRotation());
		}
		if (DownedPartySwitch == Request) { CancelDownedPartySwitch(); }
		if (auto* Input = Controller->FindComponentByClass<UCharacterControlComponent>()) { Input->EnableAllInputs(); }
		return;
	}
	if (!Request->Input.IsValid())
	{
		if (auto* Input = Controller->FindComponentByClass<UCharacterControlComponent>(); Input && Input->TrySuppressGameplayInput(this, Request->DeathId))
		{
			Request->Input = Input;
		}
	}
	if (const FCombatPartySwitchSlot* Active = CombatPartySwitches.Find(Controller); Active && Active->Owner.IsValid())
	{
		if (Active->RequestId != Request->CombatRequestId) { Active->Owner->CancelCombatPartySwitch(Active->RequestId); }
		QueueDownedPartySwitch(RetryInterval);
		return;
	}

	auto* Camera = Cast<ARPGPlayerCameraManager>(Controller->PlayerCameraManager);
	ABaseCharacter* Target = Request->Target.Get();
	if (!Characters->CanPossessLivingPartyMember(*Controller, Target))
	{
		if (Camera) { Camera->CancelActorCameraTransition(Request->CameraTransitionId); }
		Request->CameraTransitionId = 0;
		Target = Characters->FindNextLivingPartyMember(*Controller, *Source);
		Request->Target = Target;
		Request->bUseCurrentPosition = false;
	}
	if (!Target)
	{
		QueueDownedPartySwitch(RetryInterval);
		return;
	}
	if (Camera && (Camera->HasCameraControlOwner() || Camera->GetActorCameraTransitionId()))
	{
		QueueDownedPartySwitch(RetryInterval);
		return;
	}

	if (Request->bCombat && !Request->bUseCurrentPosition)
	{
		if (auto* Follow = GetPartyCollaboration(Source))
		{
			FGuid RequestId;
			const auto Result = Follow->RequestCombatPartySwitchInternal(Target->GetId(), ECombatPartySwitchMode::Normal, RequestId, Controller, Request->DeathId);
			if (DownedPartySwitch != Request)
			{
				if (RequestId.IsValid()) { Follow->CancelCombatPartySwitch(RequestId); }
				return;
			}
			const FCombatPartySwitchSlot* Active = CombatPartySwitches.Find(Controller);
			if (Result == ECombatPartySwitchRequestResult::Accepted && Active && Active->RequestId == RequestId)
			{
				Request->CombatRequestId = RequestId;
				QueueDownedPartySwitch(RetryInterval);
				return;
			}
		}
	}
	else if (const float Duration = Characters->GetPartySwitchCameraDuration(); !Request->bCombat && Camera && Duration > 0.0f)
	{
		Camera->ActorCameraViewTransition(Target, Duration, nullptr,
			[WeakThis = TWeakObjectPtr(this), Request, ExpectedTarget = TWeakObjectPtr(Target)](const FVector&, const FRotator& Rotation)
			{
				if (auto* Subsystem = WeakThis.Get(); Subsystem && ExpectedTarget.IsValid() && Request->Target == ExpectedTarget)
				{
					Subsystem->CommitDownedPartySwitchInPlace(Request, Rotation);
				}
			});
		Request->CameraTransitionId = Camera->GetActorCameraTransitionId();
		if (Request->CameraTransitionId)
		{
			QueueDownedPartySwitch(RetryInterval);
			return;
		}
	}
	CommitDownedPartySwitchInPlace(Request, Controller->GetControlRotation());
}

bool URPGAISubsystem::TryCommitDownedPartySwitch(ARPGPlayerController& Controller, ABaseCharacter& Source, ABaseCharacter& Target,
	FGuid DeathId, const FRotator& Rotation)
{
	const TSharedPtr<FDownedPartySwitch> Request = DownedPartySwitch;
	UWorld* World = GetWorld();
	UCharacterSubsystem* Characters = GetCharacters(World);
	if (!Request || Request->bCommitting || Request->DeathId != DeathId || Request->Controller.Get() != &Controller ||
		Request->Source.Get() != &Source || Request->Target.Get() != &Target || !World || World->bIsTearingDown || World->IsInSeamlessTravel() ||
		!Characters || !CanAdvanceDownedSwitch(Controller) ||
		(Controller.GetPawn() && Controller.GetPawn() != &Source) || Characters->GetPlayerCharacter() != &Source ||
		!Characters->IsCommittedPartyInstance(&Source) || !Characters->CanPossessLivingPartyMember(Controller, &Target) ||
		!Source.CombatComponent || !Source.CombatComponent->IsCharacterDown() || Source.CombatComponent->GetDeathPresentationId() != DeathId)
	{
		return false;
	}
	TGuardValue<bool> Committing(Request->bCommitting, true);
	return Characters->TryCommitPartyPossession(Controller, Target.GetInstanceId(), Rotation, Controller.GetPawn());
}

void URPGAISubsystem::CommitDownedPartySwitchInPlace(const TSharedPtr<FDownedPartySwitch>& Request, const FRotator& Rotation)
{
	if (DownedPartySwitch != Request) { return; }
	Request->CameraTransitionId = 0;
	ARPGPlayerController* Controller = Request->Controller.Get();
	ABaseCharacter* Source = Request->Source.Get();
	ABaseCharacter* Target = Request->Target.Get();
	const bool bCommitted = Controller && Source && Target && TryCommitDownedPartySwitch(*Controller, *Source, *Target, Request->DeathId, Rotation);
	if (DownedPartySwitch != Request) { return; }
	if (bCommitted) { CancelDownedPartySwitch(); }
	else { QueueDownedPartySwitch(RetryInterval); }
}

void URPGAISubsystem::HandleDownedCombatSwitchFinished(const FCombatPartySwitchContext& Context)
{
	if (Context.Reason != ECombatPartySwitchReason::ControlledCharacterDown || !DownedPartySwitch ||
		DownedPartySwitch->CombatRequestId != Context.RequestId) { return; }
	DownedPartySwitch->CombatRequestId.Invalidate();
	const ARPGPlayerController* Controller = DownedPartySwitch->Controller.Get();
	if (Controller && DownedPartySwitch->Target.IsValid() && Controller->GetPawn() == DownedPartySwitch->Target.Get()) { CancelDownedPartySwitch(); }
	else
	{
		DownedPartySwitch->bUseCurrentPosition = true;
		QueueDownedPartySwitch();
	}
}

void URPGAISubsystem::PresentCombatPartySwitchPhase_Implementation(ARPGPlayerController*, const FCombatPartySwitchContext&) {}

void URPGAISubsystem::PresentCombatPartySwitchOpacity_Implementation(ARPGPlayerController*, const FCombatPartySwitchContext& Context, float Opacity)
{
	if (Context.Reason != ECombatPartySwitchReason::ControlledCharacterDown || !IsValid(Context.Incoming.Get())) { return; }
	TInlineComponentArray<UMeshComponent*> Meshes(Context.Incoming.Get());
	if (Opacity > 0.f) { RestoreDownedSwitchMeshes(Context.RequestId); }
	for (UMeshComponent* Mesh : Meshes)
	{
		Mesh->SetScalarParameterValueOnMaterials(SwitchOpacity, Opacity);
		if (Opacity <= 0.f && Mesh->IsVisible())
		{
			HiddenDownedSwitchMeshes.FindOrAdd(Context.RequestId).AddUnique(Mesh);
			Mesh->SetVisibility(false);
		}
	}
}

void URPGAISubsystem::PresentCombatPartySwitchFinished_Implementation(ARPGPlayerController*, const FCombatPartySwitchContext&, ECombatPartySwitchResult) {}

void URPGAISubsystem::RestoreDownedSwitchMeshes(FGuid RequestId)
{
	TArray<TWeakObjectPtr<UMeshComponent>> Meshes;
	if (!HiddenDownedSwitchMeshes.RemoveAndCopyValue(RequestId, Meshes)) { return; }
	for (const auto& Entry : Meshes)
	{
		if (UMeshComponent* Mesh = Entry.Get()) { Mesh->SetVisibility(true); }
	}
}
