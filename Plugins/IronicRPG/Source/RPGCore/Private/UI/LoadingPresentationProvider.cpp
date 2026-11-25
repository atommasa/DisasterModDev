// Copyright Ironic Studio. All Rights Reserved.

#include "UI/LoadingPresentationProvider.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"

FSimpleDelegate ILoadingPresentationProvider::RetainFor(UObject* Owner)
{
	UWorld* World = IsValid(Owner) ? Owner->GetWorld() : nullptr;
	UGameInstance* Game = World ? World->GetGameInstance() : nullptr;
	FSimpleDelegate Release;
	if (Game)
	{
		Game->ForEachSubsystem<UGameInstanceSubsystem>([&](UGameInstanceSubsystem* Subsystem)
		{
			if (!Release.IsBound())
			{
				if (auto* Provider = Cast<ILoadingPresentationProvider>(Subsystem)) { Release = Provider->RetainLoadingPresentation(Owner); }
			}
		});
	}
	return Release;
}
