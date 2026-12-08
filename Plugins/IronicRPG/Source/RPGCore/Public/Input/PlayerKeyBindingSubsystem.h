// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "InputCoreTypes.h"
#include "Subsystems/LocalPlayerSubsystem.h"
#include "PlayerKeyBindingSubsystem.generated.h"

class ARPGPlayerController;
class UEnhancedInputLocalPlayerSubsystem;
class UEnhancedInputUserSettings;
class UEnhancedPlayerMappableKeyProfile;
class UInputMappingContext;

UENUM(BlueprintType)
enum class EPlayerKeyBindingStatus : uint8
{
	Success,
	NotReady,
	UnknownBinding,
	Locked,
	InvalidKey,
	ReservedKey,
	Conflict,
	KeyStillPressed,
	SaveFailed,
	BindingsChanged
};

USTRUCT(BlueprintType)
struct RPGCORE_API FPlayerKeyBinding
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadOnly, Category="Key Bindings")
	FName MappingName;

	UPROPERTY(BlueprintReadOnly, Category="Key Bindings")
	FText DisplayName;

	UPROPERTY(BlueprintReadOnly, Category="Key Bindings")
	FText DisplayCategory;

	UPROPERTY(BlueprintReadOnly, Category="Key Bindings")
	FKey CurrentKey;

	UPROPERTY(BlueprintReadOnly, Category="Key Bindings")
	FKey DefaultKey;

	UPROPERTY(BlueprintReadOnly, Category="Key Bindings")
	bool bCanRebind = false;

	UPROPERTY(BlueprintReadOnly, Category="Key Bindings")
	FText LockReason;
};

USTRUCT(BlueprintType)
struct RPGCORE_API FPlayerKeyBindingResult
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadOnly, Category="Key Bindings")
	EPlayerKeyBindingStatus Status = EPlayerKeyBindingStatus::Success;

	UPROPERTY(BlueprintReadOnly, Category="Key Bindings")
	FName ConflictingMappingName;

	UPROPERTY(BlueprintReadOnly, Category="Key Bindings")
	FText ConflictingDisplayName;

	UPROPERTY(BlueprintReadOnly, Category="Key Bindings")
	bool bCanSwap = false;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE(FOnPlayerKeyBindingsChanged);

/** Owns validation and persistence for the local player's authored Enhanced Input mappings. */
UCLASS()
class RPGCORE_API UPlayerKeyBindingSubsystem : public ULocalPlayerSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
	virtual void Deinitialize() override;
	virtual void PlayerControllerChanged(APlayerController* NewPlayerController) override;

	void RegisterControllerMappings(ARPGPlayerController& Controller);

	UFUNCTION(BlueprintPure, Category="RPG|Input|Key Bindings")
	bool AreKeyBindingsReady() const;

	UFUNCTION(BlueprintPure, Category="RPG|Input|Key Bindings")
	TArray<FPlayerKeyBinding> GetKeyBindings() const;

	UFUNCTION(BlueprintCallable, Category="RPG|Input|Key Bindings")
	FPlayerKeyBindingResult TryRebindKey(FName MappingName, FKey NewKey);

	// Expected keys identify the exact pair the player saw in the conflict prompt.
	UFUNCTION(BlueprintCallable, Category="RPG|Input|Key Bindings")
	FPlayerKeyBindingResult TrySwapKeyBindings(FName MappingName, FKey ExpectedCurrentKey, FName OtherMappingName, FKey ExpectedOtherKey);

	UFUNCTION(BlueprintCallable, Category="RPG|Input|Key Bindings")
	FPlayerKeyBindingResult ResetKeyBinding(FName MappingName);

	UFUNCTION(BlueprintCallable, Category="RPG|Input|Key Bindings")
	FPlayerKeyBindingResult ResetAllKeyBindings();

public:
	// Fired when the catalog is ready or after a change has been saved.
	UPROPERTY(BlueprintAssignable, Category="RPG|Input|Key Bindings")
	FOnPlayerKeyBindingsChanged OnKeyBindingsChanged;

private:
	enum class EEdit { Rebind, Swap, ResetOne, ResetAll };

	UFUNCTION()
	void HandleSettingsInitialized(const UEnhancedInputUserSettings* Settings);

	UFUNCTION()
	void HandleKeyProfileChanged(const UEnhancedPlayerMappableKeyProfile* Profile);

	void PrepareBindings();
	FPlayerKeyBindingResult EditKeyBindings(EEdit Edit, FName MappingName, FKey NewKey,
		FName OtherMappingName = NAME_None, FKey ExpectedCurrentKey = FKey());

private:
	UPROPERTY(Transient)
	TObjectPtr<UEnhancedInputLocalPlayerSubsystem> Input;

	UPROPERTY(Transient)
	TMap<TObjectPtr<const UInputMappingContext>, uint8> ContextModes;

	TWeakObjectPtr<ARPGPlayerController> MappingController;
	bool bReady = false;
	bool bEditing = false;
};
