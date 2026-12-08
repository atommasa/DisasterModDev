// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "CoreMinimal.h"
#include "DataTypes/RPGId.h"
#include "NativeGameplayTags.h"
#include "UObject/Interface.h"
#include "QuestJournal.generated.h"

namespace RPGQuestCategory
{
	RPGCORE_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Main);
	RPGCORE_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Side);
	RPGCORE_API UE_DECLARE_GAMEPLAY_TAG_EXTERN(Other);
}

USTRUCT(BlueprintType)
struct RPGCORE_API FQuestCategoryTag
{
	GENERATED_BODY()

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="Quest", meta=(DisplayName="Quest Category", Categories="Quest.Category"))
	FGameplayTag Tag;
};

struct FQuestJournalEntry
{
	FRPGId QuestId;
	FGameplayTag Category;
	FText Title;
	FText Description;
	FText Stage;
	FText Status;
	FText Objectives;
	bool bCompleted = false;
};

UINTERFACE(MinimalAPI, meta=(CannotImplementInterfaceInBlueprint))
class UQuestJournalProvider : public UInterface
{
	GENERATED_BODY()
};

class RPGCORE_API IQuestJournalProvider
{
	GENERATED_BODY()

public:
	virtual TArray<FQuestJournalEntry> ReadQuestJournal() const = 0;
	virtual FSimpleMulticastDelegate& OnQuestJournalChanged() = 0;
};
