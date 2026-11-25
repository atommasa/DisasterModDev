// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "CoreMinimal.h"
#include "RPGRootUILayout.h"
#include "Narrative/NarrativeQTETypes.h"
#include "NarrativeQTETestTypes.generated.h"

UCLASS()
class UNarrativeQTETestRoot : public URPGRootUILayout
{
 GENERATED_BODY()
protected:
 virtual void NativeOnInitialized() override;
};

UCLASS()
class UNarrativeQTEObserver : public UObject
{
 GENERATED_BODY()
public:
 UFUNCTION()
 void Presented(const FNarrativeQTEView& View) { ++ReadyCount; if (OnReady) { OnReady(); } }
 UFUNCTION()
 void Ended(FGuid ID, ENarrativeQTEResult Result) { ++EndCount; LastResult = Result; if (OnEnded) { OnEnded(); } }
public:
 int32 ReadyCount = 0;
 int32 EndCount = 0;
 ENarrativeQTEResult LastResult = ENarrativeQTEResult::Error;
 TFunction<void()> OnReady;
 TFunction<void()> OnEnded;
};
