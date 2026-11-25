// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "QuestGraph.h"
#include "QuestObjective.h"
#include "QuestNodeInfo.generated.h"

UCLASS()
class QUESTSYSTEMRUNTIME_API UQuestObjectiveGroupNodeInfo : public UQuestNodeInfo
{
	GENERATED_BODY()

public:
#if WITH_EDITOR
	void NormalizeObjectives(bool bRegenerateIds = false);
	virtual void PostEditChangeChainProperty(FPropertyChangedChainEvent& Event) override;
#endif

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Group")
	FText GroupName;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Instanced, Category="Group", meta=(TitleProperty="DisplayName"))
	TArray<TObjectPtr<UQuestObjective>> Objectives;
};

UCLASS()
class QUESTSYSTEMRUNTIME_API UQuestEndNodeInfo : public UQuestNodeInfo
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Result")
	EQuestResult Result = EQuestResult::Succeeded;
};

UCLASS()
class QUESTSYSTEMRUNTIME_API UQuestPlayDialogueNodeInfo : public UQuestNodeInfo
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Dialogue", meta=(AllowAbstract="false"))
	TSubclassOf<UDialogue> DialogueClass;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Dialogue")
	EDialogueStartMode StartMode = EDialogueStartMode::Auto;

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Dialogue",
		meta=(DisplayName="Dialogue Start", EditCondition="StartMode == EDialogueStartMode::Specific", EditConditionHides))
	FGuid StartId;
};
