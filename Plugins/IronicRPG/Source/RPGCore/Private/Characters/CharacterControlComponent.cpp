// Copyright Ironic Studio. All Rights Reserved.


#include "Characters/CharacterControlComponent.h"
#include "Characters/BaseCharacter.h"
#include "Characters/Components/CombatComponent.h"
#include "Controllers/RPGPlayerController.h"
#include "Characters/Components/RPGCharacterMovementComponent.h"
#include "Abilities/RPGAbilitySystemComponent.h"

#include "Components/InputComponent.h"
#include "EnhancedInputComponent.h"
#include "EnhancedPlayerInput.h"

#include "Camera/RPGSpringArmComponent.h"

UCharacterControlComponent::UCharacterControlComponent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	AllowedControlMode = ERPGControlMode::Gameplay;
}

void UCharacterControlComponent::InitializeComponent()
{
	Super::InitializeComponent();
}

void UCharacterControlComponent::BeginPlay()
{
	Super::BeginPlay();

	// Listen for controlled character changes
	Controller->OnControlledCharacterChanged.AddUniqueDynamic(this, &UCharacterControlComponent::OnControlledCharacterChanged);
	
	// Initial update of the controlled character
	UpdateControlledCharacter();

	EnableAllInputs();

	// Bind input actions
	if (UEnhancedInputComponent* InputComponent = CastChecked<UEnhancedInputComponent>(Controller->InputComponent))
	{
		if (LookAction)
		{
			InputComponent->BindAction(LookAction, ETriggerEvent::Triggered, this, &UCharacterControlComponent::Look);
		}
		if (ZoomAction)
		{
			InputComponent->BindAction(ZoomAction, ETriggerEvent::Triggered, this, &UCharacterControlComponent::Zoom);
		}
		if (MoveAction)
		{
			InputComponent->BindAction(MoveAction, ETriggerEvent::Triggered, this, &UCharacterControlComponent::Move);
			InputComponent->BindAction(MoveAction, ETriggerEvent::Completed, this, &UCharacterControlComponent::EndMove);
			InputComponent->BindAction(MoveAction, ETriggerEvent::Canceled, this, &UCharacterControlComponent::EndMove);
		}
		if (JumpAction)
		{
			InputComponent->BindAction(JumpAction, ETriggerEvent::Started, this, &UCharacterControlComponent::Jump);
		}
		if (SprintAction)
		{
			InputComponent->BindAction(SprintAction, ETriggerEvent::Started, this, &UCharacterControlComponent::Sprint);
		}
	}
}

void UCharacterControlComponent::UpdateControlledCharacter()
{
	if (!Controller)
	{
		return;
	}

	ControlledCharacter = Cast<ABaseCharacter>(Controller->GetPawn());
	if (ControlledCharacter)
	{
		CharacterMovement = Cast<URPGCharacterMovementComponent>(ControlledCharacter->GetCharacterMovement());
		if (CharacterMovement)
		{
			CharacterMovement->TargetDirection = FVector::ZeroVector;
		}
	}
}

void UCharacterControlComponent::EnableAllInputs()
{
	if (!Controller || !EnumHasAnyFlags(Controller->GetControlMode(), AllowedControlMode)) { return; }
	if (const auto* Pawn = Cast<ABaseCharacter>(Controller->GetPawn()); Pawn && Pawn->CombatComponent && Pawn->CombatComponent->IsCharacterDown()) { return; }
	if (GameplayInputSuppressionSource.IsValid())
	{
		bRestoreGameplayInput = true;
		return;
	}

	Super::EnableAllInputs();
	Controller->RequestHeldMovementResume();
}

void UCharacterControlComponent::DisableAllInputs()
{
	if (GameplayInputSuppressionSource.IsValid()) { bRestoreGameplayInput = false; }
	Super::DisableAllInputs();
}

bool UCharacterControlComponent::TrySuppressGameplayInput(UObject* Source, FGuid RequestId)
{
	if (!IsValid(Source) || !RequestId.IsValid() || GameplayInputSuppressionSource.IsValid()) { return false; }
	GameplayInputSuppressionSource = Source;
	GameplayInputSuppressionId = RequestId;
	bRestoreGameplayInput = InputSubsystem && InputMappingContext && InputSubsystem->HasMappingContext(InputMappingContext);
	Super::DisableAllInputs();
	return true;
}

void UCharacterControlComponent::ReleaseGameplayInputSuppression(const UObject* Source, FGuid RequestId)
{
	if (GameplayInputSuppressionSource.Get(true) != Source || GameplayInputSuppressionId != RequestId) { return; }
	const bool bRestore = bRestoreGameplayInput;
	bRestoreGameplayInput = false;
	GameplayInputSuppressionSource.Reset();
	GameplayInputSuppressionId.Invalidate();
	if (bRestore) { EnableAllInputs(); }
}

void UCharacterControlComponent::Look_Implementation(const FInputActionValue& Value)
{
	if (!ControlledCharacter)
	{
		return;
	}

	// Assuming Value is a vector with X and Y components for look direction
	FVector2D LookInput = Value.Get<FVector2D>();
	ControlledCharacter->AddControllerYawInput(LookInput.X);
	ControlledCharacter->AddControllerPitchInput(-LookInput.Y);
}

void UCharacterControlComponent::Zoom_Implementation(const FInputActionValue& Value)
{
	if (ControlledCharacter)
	{
		if (URPGSpringArmComponent* SpringArm = ControlledCharacter->FindComponentByClass<URPGSpringArmComponent>())
		{
			SpringArm->CameraZoom(Value.Get<float>());
		}
	}
}

void UCharacterControlComponent::Move_Implementation(const FInputActionValue& Value)
{
	if (!Controller || !ControlledCharacter || !CharacterMovement)
	{
		return;
	}

	FVector2D MovementVector = Value.Get<FVector2D>();

	const FVector MoveDirection = MoveInputToWorld(MovementVector, Controller->GetControlRotation());

	CharacterMovement->CharacterMove(MoveDirection, MovementVector.Length());
}

void UCharacterControlComponent::EndMove_Implementation(const FInputActionValue& Value)
{
	if (!CharacterMovement)
	{
		return;
	}

	// Reset the character movement to walking speed when movement ends
	CharacterMovement->ResetToWalkingSpeed();
}

void UCharacterControlComponent::Jump_Implementation()
{
	if (!ControlledCharacter || !ControlledCharacter->AbilitySystemComponent)
	{
		return;
	}

	ControlledCharacter->AbilitySystemComponent->TryActivateAbilityById(ControlledCharacter->GetJumpAbilityId());
}

void UCharacterControlComponent::Sprint_Implementation(const FInputActionValue& Value)
{
	if (!CharacterMovement)
	{
		return;
	}

	CharacterMovement->CharacterSprint();
}

void UCharacterControlComponent::OnControlledCharacterChanged(const ABaseCharacter* NewCharacter, const ABaseCharacter* OldCharacter)
{
	// We need to update the current character of this component first
	UpdateControlledCharacter();

	// Recover contexts' availability
	EnableAllInputs();
}

FVector UCharacterControlComponent::MoveInputToWorld(FVector2D Input, const FRotator& ControlRotation)
{
	if (Input.ContainsNaN() || ControlRotation.ContainsNaN()) { return FVector::ZeroVector; }
	const FRotationMatrix Basis(FRotator(0.0f, ControlRotation.Yaw, 0.0f));
	return Basis.GetUnitAxis(EAxis::X) * Input.Y + Basis.GetUnitAxis(EAxis::Y) * Input.X;
}

FVector UCharacterControlComponent::GetMoveIntentDirection(float DeadZone) const
{
	if (!Controller || !Controller->IsLocalController() || !ControlledCharacter || ControlledCharacter != Controller->GetPawn()
		|| !MoveAction || !InputSubsystem || !InputMappingContext
		|| !InputSubsystem->HasMappingContext(InputMappingContext)
		|| (static_cast<uint8>(Controller->GetControlMode()) & static_cast<uint8>(ERPGControlMode::Gameplay)) == 0) { return FVector::ZeroVector; }
	const auto* Input = Cast<UEnhancedPlayerInput>(Controller->PlayerInput);
	if (!Input || MoveAction->ValueType != EInputActionValueType::Axis2D) { return FVector::ZeroVector; }
	const FVector2D Value = Input->GetActionValue(MoveAction).Get<FVector2D>();
	if (Value.ContainsNaN() || Value.Size() <= DeadZone) { return FVector::ZeroVector; }
	return MoveInputToWorld(Value, Controller->GetControlRotation()).GetSafeNormal();
}
