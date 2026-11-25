// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "Nodes/NarrativeNodeInfo.h"
#include "Conditions/RPGCondition.h"
#include "NarrativeBranchNodeInfo.generated.h"

UENUM(BlueprintType)
enum class EConditionImplementationType : uint8
{
	// Use the shared RPG condition object.
	CIT_ConditionObject		UMETA(DisplayName = "Use Condition Object"),

	// Use custom blueprint function as condition source
	CIT_ConditionFunction	UMETA(DisplayName = "Use Custom BP Function"),
};

// Debugging overrides are authored in the editor and never affect packaged playback.
UENUM()
enum class ENarrativeBranchPreviewResult : uint8
{
	UseCondition UMETA(DisplayName = "Use Condition"),
	ForceTrue UMETA(DisplayName = "Force True"),
	ForceFalse UMETA(DisplayName = "Force False"),
};

/**
 * 
 */
UCLASS(Blueprintable, BlueprintType, EditInlineNew)
class NARRATIVESYSTEMRUNTIME_API UNarractiveCondition : public URPGCondition
{
	GENERATED_BODY()

public:
	virtual UWorld* GetWorld() const override;

	UFUNCTION(BlueprintPure, Category="Narrative")
	class UDialogue* GetDialogue() const;

	// Compatibility hook for existing Narrative condition Blueprints. New predicates override GetConditionText.
	UFUNCTION(BlueprintNativeEvent, Category="Condition")
	FText GetBranchNodeText(bool bInverse) const;
	virtual FText GetBranchNodeText_Implementation(bool bInverse) const { return FText(); }
	virtual FText GetConditionText_Implementation(bool bInverse) const override { return GetBranchNodeText(bInverse); }

};

/**
 * 
 */
UCLASS()
class NARRATIVESYSTEMRUNTIME_API UNarrativeBranchNodeInfo : public UNarrativeNodeInfo
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Condition")
	EConditionImplementationType ImplementationType = EConditionImplementationType::CIT_ConditionObject;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Instanced, Category="Condition", meta=(EditCondition="ImplementationType == EConditionImplementationType::CIT_ConditionObject", EditConditionHides))
	TObjectPtr<URPGCondition> Condition;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Condition", meta=(EditCondition="ImplementationType == EConditionImplementationType::CIT_ConditionObject", EditConditionHides))
	bool bInverse = false;

#if WITH_EDITORONLY_DATA
public:
	// Overrides the final result without evaluating the condition or applying inversion.
	UPROPERTY(EditAnywhere, Category="Editor Preview", meta=(DisplayName="Branch Result", EditCondition="bEnabledInEditor"))
	ENarrativeBranchPreviewResult EditorResultOverride = ENarrativeBranchPreviewResult::UseCondition;
#endif

public:
	UFUNCTION(BlueprintImplementableEvent, Category="Condition")
	bool IsConditionMet() const;

};
