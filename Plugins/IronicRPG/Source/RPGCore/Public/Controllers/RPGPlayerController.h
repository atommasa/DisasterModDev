// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "Targeting/CombatTargetingTypes.h"
#include "RPGPlayerController.generated.h"

class UCombatTargetingProfile;

DECLARE_LOG_CATEGORY_EXTERN(LogPC, Log, All);

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(
	FOnControlledCharacterChanged,
	const ABaseCharacter*, NewCharacter,
	const ABaseCharacter*, OldCharacter);

UENUM(BlueprintType, meta=(Bitflags, UseEnumValuesAsMaskValuesInEditor = "true"))
enum class ERPGControlMode : uint8
{
	None        = 0x00			UMETA(Hidden),
	Gameplay	= 0x01			UMETA(DisplayName = "Gameplay"),
	UI			= 0x02			UMETA(DisplayName = "UI"),
	Mixed		= 0x03			UMETA(DisplayName = "Mixed"), // Gameplay || UI
};
ENUM_CLASS_FLAGS(ERPGControlMode);

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOnControlModeChanged, const int32&, NewControlMode);

/**
 * The PlayerController class is the base class for Player Controllers in the IronicRPG plugin.
 */
UCLASS()
class RPGCORE_API ARPGPlayerController : public APlayerController
{
	GENERATED_BODY()
	
public:
	ARPGPlayerController(const FObjectInitializer& ObjectInitializer);

	virtual void BeginPlay() override;
	virtual void Tick(float DeltaSeconds) override;

	// Captures current attention; the ability supplies the only eligibility profile.
	bool BuildPlayerTargetingContext(FCombatTargetingContext& Context);
	void RecordSoftTargetSelection(const UCombatTargetingProfile* Profile, AActor* Candidate);

	UFUNCTION(BlueprintPure, Category="Combat|Targeting")
	AActor* GetSoftTargetCandidate() const;

	UFUNCTION(BlueprintPure, Category="Combat|Targeting")
	FVector GetTargetingMoveDirection() const;

	virtual void FlushPressedKeys() override;
	virtual bool InputKey(const FInputKeyEventArgs& Params) override;

	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;

public:
	UFUNCTION(BlueprintCallable, Category = "RPG|Controller")
	virtual void PossessCharacter(APawn* NewCharacter);

	UFUNCTION(BlueprintCallable, Category = "RPG|Controller")
	virtual void PossessCharacterWithMode(APawn* NewCharacter, ERPGControlMode ControlMode);

	void PossessPartyCharacter(ABaseCharacter* NewCharacter);
	void FlushPressedKeysForPartySwitch();
	void DiscardHeldMovementKeys(TConstArrayView<FKey> Keys);

	virtual void OnPossess(APawn* InPawn) override;
	virtual void OnUnPossess() override;

	UFUNCTION(BlueprintCallable, Category = "RPG|Controller")
	ERPGControlMode GetControlMode() const { return CurrentControlMode; }

	// Every explicit request advances this revision, including requests for the same mode.
	uint64 GetControlModeRevision() const { return ControlModeRevision; }

	UFUNCTION(BlueprintCallable, Category = "RPG|Controller")
	void SetControlMode(ERPGControlMode NewControlMode);
	void SetUIControlModePreservingPressedKeys();
	bool IsExclusiveControlActive() const { return ExclusiveControlId.IsValid(); }
	bool SetExclusiveControlMode(FGuid SourceId, ERPGControlMode Mode);
	void ReleaseExclusiveControl(FGuid SourceId, ERPGControlMode NextMode);

public:
	// Called when the controlled character chenges, provides a delegate for other components to listen to
	UPROPERTY(BlueprintAssignable, Category = "RPG|Controller")
	FOnControlledCharacterChanged OnControlledCharacterChanged;

	// Called when the control mode changes
	UPROPERTY(BlueprintAssignable, Category = "RPG|Controller")
	FOnControlModeChanged OnControlModeChanged;

public:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Combat|Targeting")
	bool bEnablePlayerSoftTargeting = true;
	// Inline settings for player attention and movement-intent selection.
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category="Combat|Targeting")
	FPlayerSoftTargetingSettings SoftTargetingSettings;
private:
	friend class UCharacterControlComponent;

	bool CaptureTargetingView(FCombatTargetView& View) const;
	void ResetSoftTargeting();
	void SetControlModeInternal(ERPGControlMode NewControlMode, bool bFlushEnginePressedKeys);
	void ClearInputState(bool bFlushEnginePressedKeys, bool bPreserveHeldMovement = false);
	void FlushPressedKeysForPossession();
	bool CanResumeHeldMovement() const;
	void CollectHeldDigitalKeys(TArray<FKey>& HeldKeys) const;
	void RequestHeldMovementResume();

	UFUNCTION()
	void ResumeHeldMovement();

private:
	TWeakObjectPtr<AActor> SoftTargetCandidate;
	TWeakObjectPtr<const UCombatTargetingProfile> SoftTargetingProfile;
	TWeakObjectPtr<APawn> SoftTargetingPawn;
	double NextSoftTargetUpdate = 0.0;
	uint64 MoveIntentSuppressedFrame = MAX_uint64;
	uint64 ControlModeRevision = 0;
	FGuid ExclusiveControlId;
	TArray<FKey> PendingHeldMovementKeys;
	bool bPartySwitchPossession = false;
protected:
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, DisplayName = "Default Control Mode")
	ERPGControlMode CurrentControlMode;

};
