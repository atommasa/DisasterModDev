// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"

namespace UE::IronicRPG::Combat
{
	/** Actor lifetime, requested death and GAS death tags, independent of sight or team policy. */
	RPGCORE_API bool IsActorAvailable(const AActor* Actor);
}
