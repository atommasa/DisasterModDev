// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "Characters/EnemyEncounter.h"
#include "QuestObjective.h"
#include "QuestObjectiveDefeatEnemyGroup.generated.h"

class AEnemyGroup;

UENUM(BlueprintType)
enum class EEnemyGroupDefeatRequirement : uint8 { AllMembers, RequiredCount };

UENUM(BlueprintType)
enum class EQuestEnemyGroupBindingMode : uint8 { DirectReference };

UCLASS(DisplayName="Defeat Enemy Group")
class QUESTSYSTEMRUNTIME_API UQuestObjectiveDefeatEnemyGroup : public UQuestObjective
{
	GENERATED_BODY()
public:
	virtual FText GetDisplayLabel() const override;
	virtual bool ValidateDefinition(FString& Diagnostic) const override;

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Defeat Enemies")
	EQuestEnemyGroupBindingMode BindingMode = EQuestEnemyGroupBindingMode::DirectReference;
	// Required scene reference. A fight that still needs to run requires a loaded group in the quest world.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Defeat Enemies", meta=(EditCondition="BindingMode == EQuestEnemyGroupBindingMode::DirectReference", EditConditionHides))
	TSoftObjectPtr<AEnemyGroup> EnemyGroupReference;
	// Optional lookup for acknowledging a clear while the referenced group is unloaded.
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Defeat Enemies")
	FEnemyEncounterKey SavedEncounter;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Defeat Enemies")
	EEnemyGroupDefeatRequirement Completion = EEnemyGroupDefeatRequirement::AllMembers;
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Defeat Enemies", meta=(EditCondition="Completion == EEnemyGroupDefeatRequirement::RequiredCount", EditConditionHides, ClampMin="1"))
	int32 RequiredCount = 1;
	UPROPERTY(Transient, DuplicateTransient, BlueprintReadOnly, Category="Defeat Enemies")
	FString LastDiagnostic;

protected:
	virtual void OnActivated_Implementation() override;
	virtual EQuestObjectiveEvaluation EvaluateObjective_Implementation() override;
	virtual void OnDeactivated_Implementation(EQuestObjectiveState Result) override;

private:
	UFUNCTION()
	void HandleGroupChanged(AEnemyGroup* Group);

private:
	UPROPERTY(Transient, DuplicateTransient)
	TWeakObjectPtr<AEnemyGroup> ActiveGroup;
	bool bPreviouslyCleared = false;
};
