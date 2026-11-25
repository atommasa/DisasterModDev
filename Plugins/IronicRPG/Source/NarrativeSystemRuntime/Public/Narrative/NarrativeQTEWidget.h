// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Widgets/WidgetBase.h"
#include "NarrativeQTEWidget.generated.h"

class UTextBlock;
class UProgressBar;

// Optional native fallback. Custom WidgetBase Blueprints may instead query GetQTEView on the owning component.
UCLASS(Blueprintable)
class NARRATIVESYSTEMRUNTIME_API UNarrativeQTEWidget : public UWidgetBase
{
	GENERATED_BODY()

public:
	UNarrativeQTEWidget(const FObjectInitializer& Initializer);

protected:
	virtual void NativeOnInitialized() override;
	virtual void NativeTick(const FGeometry& Geometry, float DeltaTime) override;

private:
	UPROPERTY(Transient)
	TObjectPtr<UTextBlock> Prompt;
	UPROPERTY(Transient)
	TObjectPtr<UProgressBar> Progress;
 UPROPERTY(Transient)
 TObjectPtr<UProgressBar> CompletionProgress;
 UPROPERTY(Transient)
 TObjectPtr<UTextBlock> Countdown;
};
