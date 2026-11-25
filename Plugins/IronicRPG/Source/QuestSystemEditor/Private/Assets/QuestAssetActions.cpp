// Copyright Ironic Studio. All Rights Reserved.
#include "Assets/QuestAssetActions.h"
#include "Assets/QuestAssetEditor.h"
#include "QuestBlueprint.h"

UClass* FQuestAssetActions::GetSupportedClass() const { return UQuestBlueprint::StaticClass(); }
void FQuestAssetActions::OpenAssetEditor(const TArray<UObject*>& Objects, TSharedPtr<IToolkitHost> Host)
{
	for (UObject* Object : Objects)
	{
		if (auto* Blueprint = Cast<UQuestBlueprint>(Object))
		{
			const auto Editor = MakeShared<FQuestAssetEditor>();
			Editor->InitBlueprintEditor(Host ? EToolkitMode::WorldCentric : EToolkitMode::Standalone, Host, { Blueprint }, false);
		}
	}
}
