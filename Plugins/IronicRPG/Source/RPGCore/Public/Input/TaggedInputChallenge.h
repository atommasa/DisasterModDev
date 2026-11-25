// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Input/TaggedInputEvent.h"
#include "TaggedInputChallenge.generated.h"

UENUM(BlueprintType)
enum class ETaggedInputChallengeMode : uint8 { Press, Mash, Hold };

UENUM(BlueprintType)
enum class ETaggedInputHoldReleasePolicy : uint8 { Reset, Retain };

UENUM(BlueprintType)
enum class ETaggedInputChallengeResult : uint8 { Pending, Success, Depleted, Incomplete };

USTRUCT(BlueprintType)
struct RPGCORE_API FTaggedInputMashSettings
{
 GENERATED_BODY()

public:
 bool Validate(FString& Diagnostic) const;

public:
 UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Mash", meta=(ClampMin="0", ClampMax="1"))
 double InitialProgress = 0;
 UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Mash", meta=(ClampMin="0.000001", ClampMax="1"))
 double GainPerPress = 0.2;
 UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Mash")
 bool bEnableOpposition = false;
 UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Mash",
  meta=(ClampMin="0.001", Units="s", EditCondition="bEnableOpposition", EditConditionHides))
 double DecayInterval = 0.2;
 UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Mash",
  meta=(ClampMin="0", ClampMax="1", EditCondition="bEnableOpposition", EditConditionHides))
 double DecayAmount = 0.05;
 UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Mash")
 bool bSucceedOnThreshold = true;
 UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Mash", meta=(ClampMin="0.000001", ClampMax="1"))
 double SuccessThreshold = 1;
 UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Mash")
 bool bFailOnZero = false;
};

USTRUCT(BlueprintType)
struct RPGCORE_API FTaggedInputChallengeSettings
{
 GENERATED_BODY()

public:
 bool Validate(FString& Diagnostic) const;
 bool Serialize(FArchive& Ar);
 void PostSerialize(const FArchive& Ar);

public:
 UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Input")
 ETaggedInputChallengeMode InputMode = ETaggedInputChallengeMode::Press;
 UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Input",
  meta=(EditCondition="InputMode == ETaggedInputChallengeMode::Mash", EditConditionHides))
 FTaggedInputMashSettings Mash;
 // Retained only to load legacy assets; PostSerialize converts their count to a normalized gain.
 UPROPERTY()
 int32 RequiredPressCount = 5;
 UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Input",
  meta=(ClampMin="0.01", UIMin="0.01", Units="s", EditCondition="InputMode == ETaggedInputChallengeMode::Hold", EditConditionHides))
 float RequiredHoldTime = 1.f;
 UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Input",
  meta=(EditCondition="InputMode == ETaggedInputChallengeMode::Hold", EditConditionHides))
 ETaggedInputHoldReleasePolicy HoldReleasePolicy = ETaggedInputHoldReleasePolicy::Reset;
};

template<>
struct TStructOpsTypeTraits<FTaggedInputChallengeSettings> : TStructOpsTypeTraitsBase2<FTaggedInputChallengeSettings>
{
 enum { WithSerializer = true, WithPostSerialize = true };
};

USTRUCT(BlueprintType)
struct RPGCORE_API FTaggedInputChallengeProgress
{
 GENERATED_BODY()

public:
 UPROPERTY(BlueprintReadOnly, Category="Input")
 ETaggedInputChallengeMode InputMode = ETaggedInputChallengeMode::Press;
 UPROPERTY(BlueprintReadOnly, Category="Input")
 float Progress = 0;
 UPROPERTY(BlueprintReadOnly, Category="Input")
 int32 PressCount = 0;
 // Minimum presses from the initial value without decay. Kept for existing count-based displays.
 UPROPERTY(BlueprintReadOnly, Category="Input")
 int32 RequiredPressCount = 0;
 UPROPERTY(BlueprintReadOnly, Category="Input")
 float HeldTime = 0;
 UPROPERTY(BlueprintReadOnly, Category="Input")
 float RequiredHoldTime = 0;
 UPROPERTY(BlueprintReadOnly, Category="Input")
 bool bInputHeld = false;
 UPROPERTY(BlueprintReadOnly, Category="Input")
 float SuccessThreshold = 1;
 UPROPERTY(BlueprintReadOnly, Category="Input")
 bool bOppositionEnabled = false;
 UPROPERTY(BlueprintReadOnly, Category="Input")
 bool bSucceedOnThreshold = true;
 UPROPERTY(BlueprintReadOnly, Category="Input")
 ETaggedInputChallengeResult Result = ETaggedInputChallengeResult::Pending;
};

// Per-consumer recognition. The caller authorizes capture and supplies active time before each input and deadline.
class RPGCORE_API FTaggedInputChallenge
{
public:
 bool Configure(const FTaggedInputChallengeSettings& InSettings, FGameplayTag InTag, FString& Diagnostic);
 bool HandleEvent(const FTaggedInputEvent& Event);
 bool Advance(double ActiveSeconds);
 ETaggedInputChallengeResult Finish();
 void Suspend();
 bool IsComplete() const { return Result == ETaggedInputChallengeResult::Success; }
 bool IsResolved() const { return Result != ETaggedInputChallengeResult::Pending; }
 ETaggedInputChallengeResult GetResult() const { return Result; }
 double GetRemainingHoldTime() const;
 FTaggedInputChallengeProgress GetProgress() const;

private:
 void ApplyReleasePolicy();
 void EvaluateMash();
 bool HasMashThreshold() const;

private:
 FTaggedInputChallengeSettings Settings;
 FGameplayTag Tag;
 TMap<FGuid, FGuid> PressSources;
 double HeldTime = 0;
 double MashProgress = 0;
 double DecayRemainder = 0;
 int32 PressCount = 0;
 ETaggedInputChallengeResult Result = ETaggedInputChallengeResult::Pending;
 bool bConfigured = false;
};
