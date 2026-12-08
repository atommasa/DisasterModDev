// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "Engine/DeveloperSettings.h"
#include "InputCoreTypes.h"
#include "PlayerKeyBindingSettings.generated.h"

/** Project rules for the keyboard and mouse bindings offered to local players. */
UCLASS(config=IronicRPG, defaultconfig, meta=(DisplayName="Player Key Bindings"))
class RPGCORE_API UPlayerKeyBindingSettings : public UDeveloperSettings
{
	GENERATED_BODY()

public:
	virtual FName GetCategoryName() const override { return TEXT("Ironic"); }

public:
	// Escape is already reserved for cancelling key capture.
	UPROPERTY(EditAnywhere, config, Category="Key Bindings")
	TArray<FKey> AdditionalReservedKeys;

	// Enable when the project uses Mixed mode to operate Gameplay and UI together.
	UPROPERTY(EditAnywhere, config, Category="Key Bindings")
	bool bCheckMixedControlMode = false;
};
