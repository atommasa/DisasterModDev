// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Transitions/ScreenTransitionTypes.h"
#include "DialogueTransitionStyle.generated.h"

class UMaterialInterface;
class UDialogueTransitionWidget;

USTRUCT(BlueprintType)
struct UIFRAMEWORK_API FScreenTransitionAppearance
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Transition")
	EScreenTransitionRenderMode Mode = EScreenTransitionRenderMode::Material;

	// A null material uses a solid overlay. Material assets must use the User Interface domain.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Material",
		meta=(EditCondition="Mode == EScreenTransitionRenderMode::Material", EditConditionHides))
	TObjectPtr<UMaterialInterface> Material;

	// Alpha is controlled by the transition; this color supplies RGB for the solid-color fallback.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Material",
		meta=(EditCondition="Mode == EScreenTransitionRenderMode::Material && Material == nullptr", EditConditionHides, HideAlphaChannel))
	FLinearColor Color = FLinearColor::Black;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Material",
		meta=(EditCondition="Mode == EScreenTransitionRenderMode::Material && Material != nullptr", EditConditionHides, MaterialSource="Material"))
	FMaterialParameterOverrides Parameters;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Widget",
		meta=(EditCondition="Mode == EScreenTransitionRenderMode::Widget", EditConditionHides, AllowAbstract="false"))
	TSubclassOf<UDialogueTransitionWidget> WidgetClass;
};

// Reusable appearance only; each request receives its own runtime widget or dynamic material.
UCLASS(BlueprintType)
class UIFRAMEWORK_API UDialogueTransitionStyle : public UDataAsset
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Transition")
	FScreenTransitionAppearance Appearance;
};
