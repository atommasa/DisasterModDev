// Copyright Ironic Studio. All Rights Reserved.
#pragma once

#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "DataTypes/RPGId.h"
#include "QuestBlueprint.generated.h"

class UQuestGraph;

UCLASS(BlueprintType)
class QUESTSYSTEMRUNTIME_API UQuestBlueprint : public UBlueprint
{
	GENERATED_BODY()

public:
	static const FName QuestGraphName;
	static const FName QuestEventGraphName;

public:
#if WITH_EDITOR
	virtual UClass* GetBlueprintClass() const override;
	virtual FPrimaryAssetId GetPrimaryAssetId() const override;
	virtual void GetAssetRegistryTags(FAssetRegistryTagsContext Context) const override;
	virtual void PostDuplicate(EDuplicateMode::Type DuplicateMode) override;
#endif
public:
	// Authored on this Blueprint, independent of its parent; the generated class carries the cooked copy.
	UPROPERTY()
	FRPGId AuthoredId;
};

UCLASS()
class QUESTSYSTEMRUNTIME_API UQuestBlueprintGeneratedClass : public UBlueprintGeneratedClass
{
	GENERATED_BODY()

public:
	UPROPERTY()
	FRPGId QuestId;

	UPROPERTY()
	TObjectPtr<UQuestGraph> RuntimeGraph;
};
