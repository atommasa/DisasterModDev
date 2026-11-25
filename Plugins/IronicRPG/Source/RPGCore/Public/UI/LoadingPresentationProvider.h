// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/Interface.h"
#include "LoadingPresentationProvider.generated.h"

UINTERFACE(MinimalAPI, meta=(CannotImplementInterfaceInBlueprint))
class ULoadingPresentationProvider : public UInterface
{
	GENERATED_BODY()
};

// Keeps an existing loading cover visible while a same-world owner prepares the next presentation.
class RPGCORE_API ILoadingPresentationProvider
{
	GENERATED_BODY()

public:
	// Returns an idempotent, weakly bound release callback, or an unbound callback if there is no existing cover.
	virtual FSimpleDelegate RetainLoadingPresentation(UObject* Owner) = 0;
	// Finds a provider in the owner's GameInstance. The owner must belong to the same world as the visible cover.
	static FSimpleDelegate RetainFor(UObject* Owner);
};
