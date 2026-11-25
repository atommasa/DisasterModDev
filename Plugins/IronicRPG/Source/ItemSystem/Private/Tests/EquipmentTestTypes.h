// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "Characters/BaseCharacter.h"
#include "EquipmentTestTypes.generated.h"

UCLASS()
class AEquipmentTestCharacter : public ABaseCharacter
{
	GENERATED_BODY()

public:
	virtual void PreloadAnimData(TFunction<void()> Callback) override { Callback(); }
};
