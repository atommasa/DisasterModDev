

#pragma once

#include "CoreMinimal.h"
#include "GameplayTagContainer.h"
#include "UObject/NoExportTypes.h"
#include "Nodes/DialogueVariableParsable.h"
#include "NarrativeNodeInfo.h"
#include "Narrative/DialogueDataTypes.h"
#include "Narrative/DialogueCameraTypes.h"
#include "NarrativePlayerOptionsNodeInfo.generated.h"

/**
 * 
 */
UCLASS(BlueprintType)
class NARRATIVESYSTEMRUNTIME_API UNarrativePlayerOptionsNodeInfo : public UNarrativeNodeInfo, public IDialogueVariableParsable
{
	GENERATED_BODY()

public:
	UNarrativePlayerOptionsNodeInfo() { CameraShot.Mode = EDialogueCameraMode::KeepCurrent; }

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Camera")
	FDialogueCameraShot CameraShot;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="UI")
	FGameplayTag PresentationTag;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Options")
	TArray<FOptionLine> Options;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Options|Display")
	EOptionSelectedDisplayPolicy SelectedDisplayPolicy = EOptionSelectedDisplayPolicy::ShowAsSelected;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Options|Display")
	EOptionDisabledDisplayPolicy DisabledDisplayPolicy = EOptionDisabledDisplayPolicy::ShowDisabled;

public:
	UFUNCTION(BlueprintImplementableEvent, Category="Options")
	bool IsOptionSelectable(const UNarrativePlayerOptionsNodeInfo* NodeInfo, int32 OptionIndex) const;

public: // IDialogueVariableParsable interface
	virtual void GetDialogueLinesForVariableParsing(TArray<FDialogueLine>& OutDialogueLines) const override;

#if WITH_EDITOR
private:
	virtual void PostEditChangeChainProperty(FPropertyChangedChainEvent& PropertyChangedChainEvent) override;
#endif // WITH_EDITOR

};
