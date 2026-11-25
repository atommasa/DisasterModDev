// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "StateTree/StateTreeStrafeAroundPlayerTask.h"

namespace UE::IronicRPG::Strafe
{
	inline ECombatPositioningPhase SelectPhase(ECombatPositioningPhase Previous, float Distance, float Enter, float Exit,
		float StrafeEnter, float StrafeExit)
	{
		if (Distance > Exit || (Previous == ECombatPositioningPhase::Chase && Distance > Enter)) { return ECombatPositioningPhase::Chase; }
		if (Distance <= StrafeEnter || (Previous == ECombatPositioningPhase::Strafe && Distance < StrafeExit))
		{
			return ECombatPositioningPhase::Strafe;
		}
		return ECombatPositioningPhase::Approach;
	}
}
