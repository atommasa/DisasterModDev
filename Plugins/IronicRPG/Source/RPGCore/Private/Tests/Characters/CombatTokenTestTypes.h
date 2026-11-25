// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "Characters/Components/CombatComponent.h"
#include "CombatTokenTestTypes.generated.h"

UCLASS()
class UCombatTokenTestComponent : public UCombatComponent
{
	GENERATED_BODY()
public:
	void SetCapacity(int32 Value) { MaxCombatTokensAmount = Value; }
};
