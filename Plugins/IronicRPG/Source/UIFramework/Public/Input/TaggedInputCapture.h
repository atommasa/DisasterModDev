// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "InputCoreTypes.h"
#include "Input/TaggedInputEvent.h"
#include "TaggedInputCapture.generated.h"

class UInputAction;
class UInputMappingContext;

USTRUCT(BlueprintType)
struct UIFRAMEWORK_API FTaggedInputBinding
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Input")
	FGameplayTag InputTag;

	// A dedicated Boolean action without modifiers/triggers; existing gameplay/UI actions are rejected.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Input")
	TObjectPtr<UInputAction> Action;
};

USTRUCT(BlueprintType)
struct UIFRAMEWORK_API FTaggedInputCaptureSettings
{
	GENERATED_BODY()

public:
	bool Validate(FString& Diagnostic) const;

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Input")
	TObjectPtr<UInputMappingContext> MappingContext;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Input", meta=(TitleProperty="InputTag"))
	TArray<FTaggedInputBinding> Bindings;
};

DECLARE_DELEGATE_OneParam(FOnCapturedInputTag, FGameplayTag);
DECLARE_DELEGATE_OneParam(FOnCapturedInputEvent, const FTaggedInputEvent&);
