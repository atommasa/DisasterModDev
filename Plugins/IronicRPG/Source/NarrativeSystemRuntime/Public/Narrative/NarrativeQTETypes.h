// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "InputCoreTypes.h"
#include "Input/TaggedInputChallenge.h"
#include "NarrativeQTETypes.generated.h"

UENUM(BlueprintType)
enum class ENarrativeQTEWindowMode : uint8
{
 TimeLimit,
 SequenceMarks UMETA(DisplayName="Sequence Mark Window"),
 UntilResolved UMETA(DisplayName="Until Resolved")
};

UENUM(BlueprintType)
enum class ENarrativeQTEWrongInputPolicy : uint8 { Ignore, Fail };

UENUM(BlueprintType)
enum class ENarrativeQTEResult : uint8 { Success, Timeout, WrongInput, Cancelled, Error, Depleted };

USTRUCT(BlueprintType)
struct NARRATIVESYSTEMRUNTIME_API FNarrativeQTEView
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadOnly, Category="QTE")
	FGuid RequestID;
	UPROPERTY(BlueprintReadOnly, Category="QTE")
	FGameplayTag RequiredInputTag;
	UPROPERTY(BlueprintReadOnly, Category="QTE")
	FGameplayTag PresentationTag;
	UPROPERTY(BlueprintReadOnly, Category="QTE")
	TArray<FKey> InputKeys;
 UPROPERTY(BlueprintReadOnly, Category="QTE")
 FTaggedInputChallengeProgress InputProgress;
	UPROPERTY(BlueprintReadOnly, Category="QTE")
	float TimeLimit = 0;
 // False means there is no deadline; TimeLimit and RemainingTime are then zero, not an expired countdown.
 UPROPERTY(BlueprintReadOnly, Category="QTE")
 bool bHasDeadline = true;
 // Effective elapsed seconds on the selected window clock. Until Resolved uses active game time across Sequence loops.
 UPROPERTY(BlueprintReadOnly, Category="QTE")
 float ElapsedTime = 0;
 UPROPERTY(BlueprintReadOnly, Category="QTE")
 ENarrativeQTEWindowMode WindowMode = ENarrativeQTEWindowMode::TimeLimit;
 UPROPERTY(BlueprintReadOnly, Category="QTE")
 bool bWindowOpen = false;
	UPROPERTY(BlueprintReadOnly, Category="QTE")
	float RemainingTime = 0;
	UPROPERTY(BlueprintReadOnly, Category="QTE")
	bool bReady = false;
	UPROPERTY(BlueprintReadOnly, Category="QTE")
	bool bSuspended = false;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FNarrativeQTEPresented, const FNarrativeQTEView&, View);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FNarrativeQTEEnded, FGuid, RequestID, ENarrativeQTEResult, Result);
