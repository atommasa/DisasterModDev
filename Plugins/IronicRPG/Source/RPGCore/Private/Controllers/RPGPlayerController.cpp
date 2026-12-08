// Copyright Ironic Studio. All Rights Reserved.


#include "Controllers/RPGPlayerController.h"
#include "Characters/BaseCharacter.h"
#include "Characters/CharacterControlComponent.h"
#include "Characters/Components/CombatComponent.h"
#include "Abilities/RPGAbilitySystemComponent.h"
#include "Abilities/RPGGameplayAbility.h"
#include "EnhancedActionKeyMapping.h"
#include "EnhancedInputSubsystems.h"
#include "EnhancedPlayerInput.h"
#include "InputKeyEventArgs.h"
#include "Input/PlayerKeyBindingSubsystem.h"

DEFINE_LOG_CATEGORY(LogPC);

ARPGPlayerController::ARPGPlayerController(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	
}

void ARPGPlayerController::BeginPlay()
{
	if (auto* KeyBindings = ULocalPlayer::GetSubsystem<UPlayerKeyBindingSubsystem>(GetLocalPlayer()))
	{
		KeyBindings->RegisterControllerMappings(*this);
	}

	Super::BeginPlay();
	
	SetControlModeInternal(CurrentControlMode, true);

}

void ARPGPlayerController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	FlushPressedKeys();
	if (auto* Input = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer()))
	{
		Input->ControlMappingsRebuiltDelegate.RemoveDynamic(this, &ARPGPlayerController::ResumeHeldMovement);
	}
	ResetSoftTargeting();
	OnControlModeChanged.Clear();

	Super::EndPlay(EndPlayReason);
}

void ARPGPlayerController::PossessCharacter(APawn* NewCharacter)
{
	PossessCharacterWithMode(NewCharacter, CurrentControlMode);
}

void ARPGPlayerController::PossessPartyCharacter(ABaseCharacter* NewCharacter)
{
	TGuardValue<bool> PartySwitchPossession(bPartySwitchPossession, true);
	PossessCharacter(NewCharacter);
}

void ARPGPlayerController::PossessCharacterWithMode(APawn* NewCharacter, ERPGControlMode ControlMode)
{
	if (!IsValid(NewCharacter))
	{
		UE_LOG(LogPC, Warning, TEXT("PossessCharacterWithMode was called with an invalid pawn."));
		return;
	}

	// Re-possessing the pawn we already own is not a no-op for this controller's
	// OnPossess implementation: OldCharacter and NewCharacter become the same
	// actor, which would otherwise re-enable its AI controller and let it take
	// the pawn away from this PlayerController. This commonly happens when the
	// current party member is reused by SpawnNewPartyMembers.
	if (GetPawn() != NewCharacter)
	{
		Possess(NewCharacter);
	}
	else
	{
		UE_LOG(LogPC, Verbose, TEXT("PossessCharacterWithMode skipped; already possessing %s."), *GetNameSafe(NewCharacter));
	}
	
	if (ControlMode != CurrentControlMode)
	{
		SetControlMode(ControlMode);
	}
}

void ARPGPlayerController::OnPossess(APawn* InPawn)
{
	if (GetPawn() && GetPawn() != InPawn) { FlushPressedKeysForPossession(); }
	ResetSoftTargeting();
	// Get the old and new characters (the old character must get before calling Super::OnPossess)
	ABaseCharacter* OldCharacter = Cast<ABaseCharacter>(GetPawn());
	ABaseCharacter* NewCharacter = Cast<ABaseCharacter>(InPawn);
	bool UnusedHandoff = false;
	TGuardValue<bool> HandoffGuard(NewCharacter ? NewCharacter->bPlayerControlHandoff : UnusedHandoff, true);
	if (NewCharacter)
	{
		TArray<TWeakObjectPtr<URPGGameplayAbility>> ActiveAbilities;
		if (auto* ASC = NewCharacter->FindComponentByClass<URPGAbilitySystemComponent>())
		{
			FScopedAbilityListLock AbilityLock(*ASC);
			for (const FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
			{
				for (UGameplayAbility* Instance : Spec.GetAbilityInstances())
				{
					if (auto* Ability = Cast<URPGGameplayAbility>(Instance); Ability && Ability->IsActive()) { ActiveAbilities.Add(Ability); }
				}
			}
		}
		for (const auto& Entry : ActiveAbilities)
		{
			if (auto* Ability = Entry.Get()) { Ability->PrepareForPlayerControlHandoff(this); }
		}
		NewCharacter->SetAIControl(false);
	}

	Super::OnPossess(InPawn);
	if (IsValid(NewCharacter) && GetPawn() == NewCharacter && NewCharacter->GetController() == this)
	{
		if (auto* ASC = NewCharacter->FindComponentByClass<URPGAbilitySystemComponent>(); ASC && ASC->AbilityActorInfo.IsValid()
			&& ASC->AbilityActorInfo->AvatarActor.Get() == NewCharacter)
		{
			ASC->RefreshAbilityActorInfo();
		}
	}

	// When possession is requested for the pawn already owned by this
	// PlayerController, OldCharacter and NewCharacter are the same actor.
	// Never restore AI control in that case: the AI controller would possess
	// the current player pawn and leave this controller with no controlled pawn.
	if (IsValid(OldCharacter) && OldCharacter != NewCharacter &&
		(!OldCharacter->CombatComponent || !OldCharacter->CombatComponent->IsCharacterDown()))
	{
		OldCharacter->SetAIControl(true);
	}

	// Broadcast that the controlled character has changed
	OnControlledCharacterChanged.Broadcast(NewCharacter, OldCharacter);
}

void ARPGPlayerController::OnUnPossess()
{
	FlushPressedKeysForPossession();
	ResetSoftTargeting();
	Super::OnUnPossess();
}

void ARPGPlayerController::FlushPressedKeysForPossession()
{
	if (bPartySwitchPossession) { FlushPressedKeysForPartySwitch(); }
	else { FlushPressedKeys(); }
}

void ARPGPlayerController::FlushPressedKeysForPartySwitch()
{
	if (!EnumHasAnyFlags(CurrentControlMode, ERPGControlMode::Gameplay) || !CanResumeHeldMovement())
	{
		FlushPressedKeys();
		return;
	}

	CollectHeldDigitalKeys(PendingHeldMovementKeys);
	ClearInputState(true, true);
}

bool ARPGPlayerController::CanResumeHeldMovement() const
{
	const auto* CharacterControl = FindComponentByClass<UCharacterControlComponent>();
	return GetPawn() && IsLocalController() && CharacterControl && CharacterControl->GetMoveAction() && Cast<UEnhancedPlayerInput>(PlayerInput);
}

void ARPGPlayerController::CollectHeldDigitalKeys(TArray<FKey>& HeldKeys) const
{
	TArray<FKey> Keys;
	EKeys::GetAllKeys(Keys);
	for (const FKey& Key : Keys)
	{
		const FKeyState* State = PlayerInput->GetKeyState(Key);
		if (!Key.IsDigital() || !State) { continue; }

		const bool bHasPendingEvent = !State->EventAccumulator[IE_Pressed].IsEmpty() || !State->EventAccumulator[IE_Repeat].IsEmpty()
			|| !State->EventAccumulator[IE_Released].IsEmpty();
		const bool bHeld = bHasPendingEvent ? !State->RawValueAccumulator.IsNearlyZero()
			: !State->RawValue.IsNearlyZero() || (State->bDown && State->EventCounts[IE_Released].IsEmpty());
		if (bHeld) { HeldKeys.AddUnique(Key); }
	}
}

void ARPGPlayerController::SetControlMode(ERPGControlMode NewControlMode)
{
	if (!IsExclusiveControlActive()) { SetControlModeInternal(NewControlMode, true); }
}

void ARPGPlayerController::SetUIControlModePreservingPressedKeys()
{
	if (!IsExclusiveControlActive()) { SetControlModeInternal(ERPGControlMode::UI, false); }
}

bool ARPGPlayerController::SetExclusiveControlMode(FGuid SourceId, ERPGControlMode Mode)
{
	if (!SourceId.IsValid() || (Mode != ERPGControlMode::None && Mode != ERPGControlMode::UI)) { return false; }
	if (IsExclusiveControlActive())
	{
		if (ExclusiveControlId != SourceId) { return false; }
		if (CurrentControlMode == Mode) { return true; }
	}
	else
	{
		ExclusiveControlId = SourceId;
		SetIgnoreMoveInput(true);
		SetIgnoreLookInput(true);
	}
	SetControlModeInternal(Mode, true);
	return ExclusiveControlId == SourceId;
}

void ARPGPlayerController::ReleaseExclusiveControl(FGuid SourceId, ERPGControlMode NextMode)
{
	if (!SourceId.IsValid() || SourceId != ExclusiveControlId) { return; }

	ExclusiveControlId.Invalidate();
	SetIgnoreMoveInput(false);
	SetIgnoreLookInput(false);
	SetControlModeInternal(NextMode, true);
}

void ARPGPlayerController::SetControlModeInternal(ERPGControlMode NewControlMode, bool bFlushEnginePressedKeys)
{
	UE_LOG(LogPC, Log, TEXT("Control mode changed to %s"), *UEnum::GetValueAsString(NewControlMode));
	TArray<FKey> HeldKeys;
	const APawn* InputPawn = GetPawn();
	const bool bCarryIntoUI = CurrentControlMode != ERPGControlMode::None && NewControlMode == ERPGControlMode::UI;
	const bool bReturnToGameplay = CurrentControlMode == ERPGControlMode::UI && NewControlMode == ERPGControlMode::Gameplay;
	if (bFlushEnginePressedKeys && (bCarryIntoUI || bReturnToGameplay) && CanResumeHeldMovement())
	{
		CollectHeldDigitalKeys(HeldKeys);
		if (CurrentControlMode == ERPGControlMode::UI)
		{
			// These keys can still be held even though entering UI cleared the engine's key state.
			for (const FKey& Key : PendingHeldMovementKeys) { HeldKeys.AddUnique(Key); }
		}
	}

	CurrentControlMode = NewControlMode;
	const uint64 Revision = ++ControlModeRevision;

	if (bFlushEnginePressedKeys) { FlushPressedKeys(); }
	else { ClearInputState(false); }

	if (!HeldKeys.IsEmpty() && ControlModeRevision == Revision && GetPawn() == InputPawn)
	{
		PendingHeldMovementKeys = MoveTemp(HeldKeys);
		if (bReturnToGameplay) { RequestHeldMovementResume(); }
	}

	OnControlModeChanged.Broadcast(static_cast<int32>(NewControlMode));
}

bool ARPGPlayerController::InputKey(const FInputKeyEventArgs& Params)
{
	const bool bGameplayKeyDown = EnumHasAnyFlags(CurrentControlMode, ERPGControlMode::Gameplay)
		&& (Params.Event == IE_Pressed || Params.Event == IE_Repeat);
	if (Params.Event == IE_Released || bGameplayKeyDown)
	{
		PendingHeldMovementKeys.Remove(Params.Key);
	}
	return Super::InputKey(Params);
}

void ARPGPlayerController::RequestHeldMovementResume()
{
	if (PendingHeldMovementKeys.IsEmpty()) { return; }
	if (auto* Input = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer()))
	{
		Input->ControlMappingsRebuiltDelegate.AddUniqueDynamic(this, &ARPGPlayerController::ResumeHeldMovement);
		Input->RequestRebuildControlMappings();
	}
}

void ARPGPlayerController::DiscardHeldMovementKeys(TConstArrayView<FKey> Keys)
{
	PendingHeldMovementKeys.RemoveAll([Keys](const FKey& Key) { return Keys.Contains(Key); });
}

void ARPGPlayerController::ResumeHeldMovement()
{
	if (auto* Input = ULocalPlayer::GetSubsystem<UEnhancedInputLocalPlayerSubsystem>(GetLocalPlayer()))
	{
		Input->ControlMappingsRebuiltDelegate.RemoveDynamic(this, &ARPGPlayerController::ResumeHeldMovement);
	}

	if (!EnumHasAnyFlags(CurrentControlMode, ERPGControlMode::Gameplay) || PendingHeldMovementKeys.IsEmpty()) { return; }

	const TArray<FKey> HeldKeys = MoveTemp(PendingHeldMovementKeys);
	const auto* CharacterControl = FindComponentByClass<UCharacterControlComponent>();
	auto* EnhancedInput = Cast<UEnhancedPlayerInput>(PlayerInput);
	const UInputAction* MoveAction = CharacterControl ? CharacterControl->GetMoveAction() : nullptr;
	if (!EnhancedInput || !MoveAction) { return; }

	const auto Mappings = EnhancedInput->GetEnhancedActionMappingsView();
	for (const FKey& Key : HeldKeys)
	{
		bool bMappedToMovement = false;
		for (const FEnhancedActionKeyMapping& Mapping : Mappings)
		{
			if (Mapping.Key != Key) { continue; }
			// Replaying a shared key could start a discrete action as well as movement.
			bMappedToMovement = Mapping.Action == MoveAction;
			if (!bMappedToMovement) { break; }
		}
		if (bMappedToMovement)
		{
			EnhancedInput->InputKey(FInputKeyEventArgs::CreateSimulated(Key, IE_Repeat, 1.0f));
		}
	}
}
