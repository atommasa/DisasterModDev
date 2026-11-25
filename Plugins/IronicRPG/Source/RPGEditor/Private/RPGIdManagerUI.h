// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"

class SDockTab;

/** Single global entry point for RPG Id maintenance. Asset editing stays in its existing workflow. */
class FRPGIdManagerUI
{
public:
	static void Register();
	static void Unregister();
	static TSharedPtr<SDockTab> Open();
};
