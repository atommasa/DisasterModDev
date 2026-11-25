// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "UObject/NoExportTypes.h"
#include "NarrativeNodeInfo.generated.h"

DECLARE_MULTICAST_DELEGATE(FOnNodeInfoPropertyChanged);

UENUM(BlueprintType)
enum class EDialogueEventType : uint8
{
	// When the dialogue line starts being displayed / played
	Starts UMETA(DisplayName = "Start Dialogue Line"),

	// When the dialogue line commits, as player chooses an option
	Commits UMETA(DisplayName = "Commit Dialogue Line"),

	// When the dialogue line finishes displaying / playing
	Finishes UMETA(DisplayName = "Finish Dialogue Line"),
};

/**
 * This class is used to store information about a narrative node.
 */
UCLASS(BlueprintType)
class NARRATIVESYSTEMRUNTIME_API UNarrativeNodeInfo : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY()
	FGuid NodeGuid = FGuid::NewGuid();

	UPROPERTY()
	FName CallableBindingName;
	
#if WITH_EDITORONLY_DATA
	// Editor preview only. Disabled nodes skip their behavior and follow output zero.
	UPROPERTY(EditAnywhere, Category="Editor Preview", meta=(DisplayName="Enabled", DisplayPriority="0"))
	bool bEnabledInEditor = true;
#endif

public: // Node Execution
	virtual UWorld* GetWorld() const override;

	UFUNCTION(BlueprintPure, Category="Narrative")
	class UDialogue* GetDialogue() const;


#if WITH_EDITOR
public:
	virtual void PostEditChangeChainProperty(FPropertyChangedChainEvent& PropertyChangedChainEvent) override;
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	virtual void PostEditUndo() override;

public:
	FOnNodeInfoPropertyChanged OnNodeInfoPropertyChanged;
#endif // WITH_EDITOR
};
