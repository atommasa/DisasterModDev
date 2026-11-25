// Copyright Ironic Studio. All Rights Reserved.

#include "Subsystems/RPGGameInstanceSubsystem.h"
#include "RPGSubsystemClassSelection.h"

bool URPGGameInstanceSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	return Super::ShouldCreateSubsystem(Outer) && ShouldCreateRPGSubsystemClass(GetClass());
}
