// Copyright Epic Games, Inc. All Rights Reserved.


#include "RPGCheatEditor.h"

#include "CharacterCheatCommands.h"
#include "HAL/IConsoleManager.h"

void FRPGCheatEditorModule::StartupModule()
{
	RegisterCharacterCheatCommands(CharacterCommands);
}

void FRPGCheatEditorModule::ShutdownModule()
{
	for (IConsoleCommand* Command : CharacterCommands)
	{
		IConsoleManager::Get().UnregisterConsoleObject(Command);
	}
	CharacterCommands.Reset();
}

IMPLEMENT_MODULE(FRPGCheatEditorModule, RPGCheatEditor)
