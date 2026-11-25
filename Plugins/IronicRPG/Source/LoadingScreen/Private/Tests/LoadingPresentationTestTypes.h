// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "LoadingScreenSubsystem.h"
#include "Widgets/WidgetBase.h"
#include "LoadingPresentationTestTypes.generated.h"

UCLASS(Hidden)
class ULoadingPresentationTestWidget : public UWidgetBase
{
	GENERATED_BODY()
};

UCLASS()
class ULoadingPresentationTestObserver : public UObject
{
	GENERATED_BODY()

public:
	UFUNCTION()
	void Stopped()
	{
		++StoppedCount;
		bCoveredAtStop = Loading.IsValid() && Loading->LoadingScreenWidget.IsValid();
		if (OnStopped) { OnStopped(); }
	}

public:
	TWeakObjectPtr<ULoadingScreenSubsystem> Loading;
	bool bCoveredAtStop = false;
	int32 StoppedCount = 0;
	TFunction<void()> OnStopped;
};
