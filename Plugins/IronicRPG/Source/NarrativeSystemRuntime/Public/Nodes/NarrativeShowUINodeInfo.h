// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "Nodes/NarrativeNodeInfo.h"
#include "Narrative/NarrativePresentationWidget.h"
#include "UIDataTypes.h"
#include "NarrativeShowUINodeInfo.generated.h"

// Shows an interactive page and waits for its explicit completion; does not change the dialogue interaction mode.
UCLASS()
class NARRATIVESYSTEMRUNTIME_API UNarrativeShowUINodeInfo : public UNarrativeNodeInfo
{
	GENERATED_BODY()

public:
	bool ValidatePresentation(FString& Diagnostic) const;

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Presentation", meta=(AllowAbstract="false"))
	TSubclassOf<UNarrativePresentationWidget> WidgetClass;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Presentation")
	FGameplayTag PresentationTag;

	// Optional authored data asset or object, supplied to the page without giving it ownership of the dialogue.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Presentation")
	TObjectPtr<UObject> ContextData;

	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Presentation")
	ERPGUILayer Layer = ERPGUILayer::Modal;

	// Cancel ends this dialogue as Cancelled; it never takes the normal output.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Presentation")
	bool bAllowCancel = false;
};
