// Copyright Ironic Studio. All Rights Reserved.
#include "Quest.h"
#include "QuestBlueprint.h"
#include "QuestGraph.h"
#include "UObject/AssetRegistryTagsContext.h"

bool UQuest::UsesBlueprintAssets() const
{
	return GetClass() == StaticClass() || Cast<UQuestBlueprintGeneratedClass>(GetClass()) != nullptr;
}

void UQuest::PostLoad()
{
	Super::PostLoad();
	if (HasAnyFlags(RF_ClassDefaultObject))
	{ if (const auto* Class = Cast<UQuestBlueprintGeneratedClass>(GetClass())) { Id = Class->QuestId; } }
}

const FName UQuestBlueprint::QuestGraphName(TEXT("QuestGraph"));
const FName UQuestBlueprint::QuestEventGraphName(TEXT("QuestEventGraph"));

UWorld* UQuest::GetWorld() const
{
	return !HasAnyFlags(RF_ClassDefaultObject) && GetOuter() ? GetOuter()->GetWorld() : nullptr;
}

const UQuestGraph* UQuest::GetRuntimeGraph() const
{
	for (const UClass* Class = GetClass(); Class; Class = Class->GetSuperClass())
	{
		if (const auto* QuestClass = Cast<UQuestBlueprintGeneratedClass>(Class); QuestClass && QuestClass->RuntimeGraph)
		{ return QuestClass->RuntimeGraph; }
	}
	return nullptr;
}

#if WITH_EDITOR
UClass* UQuestBlueprint::GetBlueprintClass() const { return UQuestBlueprintGeneratedClass::StaticClass(); }

void UQuest::PostCDOCompiled(const FPostCDOCompiledContext& Context)
{
	Super::PostCDOCompiled(Context);
	if (const auto* Class = Cast<UQuestBlueprintGeneratedClass>(GetClass())) { Id = Class->QuestId; }
}

void UQuest::SynchronizeAssetIdentity()
{
	if (auto* Blueprint = Cast<UQuestBlueprint>(GetAssetOwner()))
	{
		Blueprint->AuthoredId = Id;
		if (auto* Class = Cast<UQuestBlueprintGeneratedClass>(GetClass())) { Class->QuestId = Id; }
		Blueprint->MarkPackageDirty();
	}
}

void UQuest::PostEditChangeProperty(FPropertyChangedEvent& Event)
{
	if (!Event.Property || Event.Property->GetFName() == TEXT("Id")) { SynchronizeAssetIdentity(); }
	Super::PostEditChangeProperty(Event);
}

FPrimaryAssetId UQuestBlueprint::GetPrimaryAssetId() const { return FPrimaryAssetId(TEXT("Quest"), AuthoredId.Id); }

void UQuestBlueprint::GetAssetRegistryTags(FAssetRegistryTagsContext Context) const
{
	Super::GetAssetRegistryTags(Context);
	Context.AddTag(FAssetRegistryTag(TEXT("RPGId"), AuthoredId.ToString(), UObject::FAssetRegistryTag::TT_Alphabetical));
	Context.AddTag(FAssetRegistryTag(TEXT("RPGBlueprintType"), TEXT("Quest"), UObject::FAssetRegistryTag::TT_Alphabetical));
}

void UQuestBlueprint::PostDuplicate(EDuplicateMode::Type DuplicateMode)
{
	Super::PostDuplicate(DuplicateMode == EDuplicateMode::PIE);
	if (DuplicateMode == EDuplicateMode::Normal && !IsTemplate())
	{
		AuthoredId = {};
		if (auto* Class = Cast<UQuestBlueprintGeneratedClass>(GeneratedClass))
		{ Class->QuestId = {}; Class->GetDefaultObject<UQuest>()->Id = {}; }
	}
}
#endif
