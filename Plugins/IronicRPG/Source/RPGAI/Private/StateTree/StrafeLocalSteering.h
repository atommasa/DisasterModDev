// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
class ACharacter;
class AActor;
namespace UE::IronicRPG::Strafe
{
	bool FindLocalGoal(ACharacter& Character, AActor& Target, const FVector& PreferredGoal, float MinDistance, float Travel, float Padding,
		TFunctionRef<bool(const FVector&, FVector&)> Project, FVector& OutGoal, TFunction<bool(const FVector&)> AllowsGoal = nullptr);
}
