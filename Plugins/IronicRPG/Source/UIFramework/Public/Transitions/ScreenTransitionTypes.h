// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Materials/MaterialParameterOverrides.h"
#include "ScreenTransitionTypes.generated.h"

class UCurveFloat;

UENUM(BlueprintType)
enum class EScreenTransitionDirection : uint8
{
	FadeOut UMETA(DisplayName="Fade Out (Cover)"),
	FadeIn UMETA(DisplayName="Fade In (Reveal)")
};

UENUM(BlueprintType)
enum class EScreenTransitionRenderMode : uint8
{
	Material,
	Widget
};

UENUM(BlueprintType)
enum class EScreenTransitionResult : uint8
{
	Completed,
	Cancelled,
	Failed
};

// A lease on the screen overlay. Ownership transfer invalidates the previous lease.
USTRUCT(BlueprintType)
struct UIFRAMEWORK_API FScreenTransitionHandle
{
	GENERATED_BODY()

public:
	bool IsValid() const { return Id.IsValid(); }
	bool operator==(const FScreenTransitionHandle& Other) const { return Id == Other.Id; }
	bool operator!=(const FScreenTransitionHandle& Other) const { return !(*this == Other); }

public:
	UPROPERTY(BlueprintReadOnly, Category="Transition")
	FGuid Id;
};

USTRUCT(BlueprintType)
struct UIFRAMEWORK_API FScreenTransitionPlayback
{
	GENERATED_BODY()

public:
	// Material/solid-color playback uses UI real time. Zero applies the endpoint immediately.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Material Playback", meta=(ClampMin="0"))
	float Duration = 0.5f;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Material Playback")
	TObjectPtr<UCurveFloat> Curve;

	// Widget playback follows the authored animation length, independently of Duration and Curve.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Widget Playback", meta=(ClampMin="0.01"))
	float PlaybackSpeed = 1.0f;
};

DECLARE_MULTICAST_DELEGATE_FourParams(FScreenTransitionFinished, FScreenTransitionHandle, FGuid, EScreenTransitionResult, const FString&);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_FourParams(FScreenTransitionEvent, FScreenTransitionHandle, Handle, FGuid, PlaybackId,
	EScreenTransitionResult, Result, const FString&, Diagnostic);
