// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "Camera/RPGPlayerCameraManager.h"
#include "Controllers/RPGPlayerController.h"
#include "GameFramework/GameModeBase.h"
#include "CharacterCheatTestTypes.generated.h"

UCLASS(NotBlueprintable, Transient)
class ACharacterCheatTestController : public ARPGPlayerController
{
	GENERATED_BODY()

public:
	explicit ACharacterCheatTestController(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
	{
		PlayerCameraManagerClass = ARPGPlayerCameraManager::StaticClass();
	}
};

UCLASS(NotBlueprintable, Transient)
class ACharacterCheatTestGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ACharacterCheatTestGameMode()
	{
		PlayerControllerClass = ACharacterCheatTestController::StaticClass();
	}
};
