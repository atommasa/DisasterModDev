// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
class AActor;
class UWorld;
namespace UE::IronicRPG::Tests
{
	// GAS fixture details stay in RPGCore so consumers exercise the group interface without adding test-only module dependencies.
	RPGCORE_API AActor* CreateCombatActor(UWorld& World);
	RPGCORE_API void ConfigureCombatActor(AActor& Actor);
	RPGCORE_API void DefeatCombatActor(AActor& Actor);
}
#endif
