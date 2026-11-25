// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "MovementInputTestTypes.generated.h"

UCLASS()
class UMovementInputTestObserver : public UObject
{
	GENERATED_BODY()

public:
	UFUNCTION()
	void OnStarted() { ++StartedCount; }

	UFUNCTION()
	void OnStopped() { ++StoppedCount; }

public:
	int32 StartedCount = 0;
	int32 StoppedCount = 0;
};
