// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "NarrativeSystemComponent.h"
#include "NarrativeSequenceCallbacks.generated.h"

// A distinct receiver prevents an old player broadcast from finishing a new request.
UCLASS()
class UNarrativeSequenceCallbacks : public UObject
{
	GENERATED_BODY()

public:
	UFUNCTION()
	void Finished()
	{
		if (UNarrativeSystemComponent* Owner = Component.Get()) { Owner->HandleCutsceneFinished(Request, Player.Get()); }
	}

	UFUNCTION()
	void Stopped()
	{
		if (UNarrativeSystemComponent* Owner = Component.Get()) { Owner->HandleCutsceneStopped(Request, Player.Get()); }
	}

	UFUNCTION()
	void Paused()
	{
		if (UNarrativeSystemComponent* Owner = Component.Get()) { Owner->QueueSequenceTransition(Request, Player.Get()); }
	}

public:
	TWeakObjectPtr<UNarrativeSystemComponent> Component;
	TWeakObjectPtr<ULevelSequencePlayer> Player;
	TWeakObjectPtr<AActor> NativeGameplayBlendTarget;
	uint64 Request = 0;
};
