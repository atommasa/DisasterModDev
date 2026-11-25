// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/NoExportTypes.h"
#include "Narrative/SpeakerData.h"
#include "Narrative/DialogueDataTypes.h"
#include "Narrative/DialogueCameraTypes.h"
#include "Narrative/DialogueStartSelection.h"
#include "Dialogue.generated.h"

class UNarrativeRuntimeGraph;
class UNarrativeSystemComponent;

// Dialogue definition and per-playback Blueprint logic. Scene actors are supplied by the owning component.
UCLASS(BlueprintType, Blueprintable)
class NARRATIVESYSTEMRUNTIME_API UDialogue : public UObject
{
	GENERATED_BODY()

public:
	virtual UWorld* GetWorld() const override;
	virtual const UNarrativeRuntimeGraph* GetRuntimeGraph() const;

	UFUNCTION(BlueprintPure, Category="Narrative")
	static TArray<FDialogueStartOption> GetDialogueStarts(TSubclassOf<UDialogue> DialogueClass);

	UFUNCTION(BlueprintPure, Category="Narrative")
	UNarrativeSystemComponent* GetNarrativeComponent() const;

	UFUNCTION(BlueprintPure, Category="Narrative")
	APlayerController* GetPlayerController() const;

	UFUNCTION(BlueprintPure, Category="Narrative")
	AActor* GetPlayerActor() const;

	UFUNCTION(BlueprintPure, Category="Narrative")
	AActor* GetSpeakerActor(FGuid SpeakerGuid) const;

	UFUNCTION(BlueprintPure, Category="Narrative")
	AActor* GetCurrentSpeakerActor() const;

	UFUNCTION(BlueprintPure, Category="Narrative")
	AActor* GetDialogueSource() const;

public:
	// Exported from the source Blueprint identity during compilation; never generated per playback.
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category="Playback", AdvancedDisplay)
	FGuid DialogueId;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Playback")
	bool bAllowReplay = false;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Playback")
	EDialogueInteractionMode DefaultInteractionMode = EDialogueInteractionMode::Focused;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Playback")
	EDialogueAdvanceMode DefaultAdvanceMode = EDialogueAdvanceMode::Manual;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Playback|Auto", meta=(ClampMin="1"))
	float CharactersPerSecond = 15.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Playback|Auto", meta=(ClampMin="0.1"))
	float MinimumLineDuration = 1.0f;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Playback|Auto", meta=(ClampMin="0"))
	float AutoAdvanceDelay = 0.5f;

	// A null override uses the component profile.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Camera")
	TObjectPtr<UDialogueCameraProfile> CameraProfileOverride;

	// The speakers participating in this dialogue.
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Speakers")
	TArray<FSpeakerData> Speakers;

public:
	UFUNCTION(BlueprintNativeEvent, Category="Narrative|Variables")
	FText GetDialogueVariable(const UNarrativeNodeInfo* NodeInfo, const FDialogueLine& DialogueLine, const FName& VariableName);
	virtual FText GetDialogueVariable_Implementation(const UNarrativeNodeInfo* NodeInfo, const FDialogueLine& DialogueLine, const FName& VariableName) { return FText(); }

#if WITH_EDITOR
public:
	// Repairs legacy or duplicated speaker identities and marks the definition for saving.
	bool EnsureSpeakerGuids();
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	virtual void PostCDOCompiled(const FPostCDOCompiledContext& Context) override;

#endif // WITH_EDITOR
};
