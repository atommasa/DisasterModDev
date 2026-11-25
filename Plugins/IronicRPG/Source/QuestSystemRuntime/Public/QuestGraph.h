// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "UObject/Object.h"
#include "Narrative/DialogueStartSelection.h"
#include "QuestGraph.generated.h"

class UQuestObjective;
class UDialogue;

UENUM(BlueprintType)
enum class EQuestNodeType : uint8 { Start = 0, End = 1, ObjectiveGroup = 2, PlayDialogue = 3 };

UENUM(BlueprintType)
enum class EQuestResult : uint8 { Succeeded, Failed };

UENUM(BlueprintType)
enum class EQuestFlowOutput : uint8 { Next, Succeeded, Failed };

USTRUCT(BlueprintType)
struct QUESTSYSTEMRUNTIME_API FQuestFlowTransition
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadOnly, Category="Quest")
	EQuestFlowOutput Output = EQuestFlowOutput::Next;

	UPROPERTY(BlueprintReadOnly, Category="Quest")
	FGuid TargetNodeGuid;
};

// Authored snapshot. QuestInstance clones and validates it before executing an accepted run.
USTRUCT(BlueprintType)
struct QUESTSYSTEMRUNTIME_API FQuestCompiledNode
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadOnly, Category="Quest")
	FGuid NodeGuid;

	UPROPERTY(BlueprintReadOnly, Category="Quest")
	EQuestNodeType NodeType = EQuestNodeType::Start;

	UPROPERTY(BlueprintReadOnly, Category="Quest")
	FText Notes;

	// Original Start successor, mirrored from its Next transition for serialized compatibility.
	UPROPERTY(BlueprintReadOnly, Category="Quest")
	FGuid NextNodeGuid;

	UPROPERTY(BlueprintReadOnly, Category="Quest")
	TArray<FQuestFlowTransition> Transitions;

	UPROPERTY(BlueprintReadOnly, Category="Quest")
	FText GroupName;

	UPROPERTY(BlueprintReadOnly, Instanced, Category="Quest")
	TArray<TObjectPtr<UQuestObjective>> Objectives;

	UPROPERTY(BlueprintReadOnly, Category="Quest")
	EQuestResult EndResult = EQuestResult::Succeeded;

	UPROPERTY(BlueprintReadOnly, Category="Quest")
	TSubclassOf<UDialogue> DialogueClass;

	UPROPERTY(BlueprintReadOnly, Category="Quest")
	FDialogueStartSelection DialogueStart;
};

UCLASS(BlueprintType)
class QUESTSYSTEMRUNTIME_API UQuestGraph : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY(BlueprintReadOnly, Category="Quest")
	FGuid EntryNodeGuid;

	// False for editable drafts with missing routes or objective configuration; this is not runtime readiness.
	UPROPERTY(BlueprintReadOnly, Category="Quest")
	bool bIsFlowComplete = false;

	UPROPERTY(BlueprintReadOnly, Category="Quest")
	TArray<FQuestCompiledNode> Nodes;
};

// Editor payload is independently owned by each graph node and copied into the compiled snapshot.
UCLASS(BlueprintType)
class QUESTSYSTEMRUNTIME_API UQuestNodeInfo : public UObject
{
	GENERATED_BODY()

public:
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Quest", meta=(MultiLine="true"))
	FText Notes;
};
