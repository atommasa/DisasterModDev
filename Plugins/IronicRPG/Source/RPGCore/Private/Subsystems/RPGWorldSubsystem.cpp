// Copyright Ironic Studio. All Rights Reserved.

#include "Subsystems/RPGWorldSubsystem.h"
#include "RPGSubsystemClassSelection.h"

bool URPGWorldSubsystem::ShouldCreateSubsystem(UObject* Outer) const
{
	return Super::ShouldCreateSubsystem(Outer) && ShouldCreateRPGSubsystemClass(GetClass());
}
