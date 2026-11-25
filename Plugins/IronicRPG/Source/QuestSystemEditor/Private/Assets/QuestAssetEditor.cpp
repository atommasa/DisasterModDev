// Copyright Ironic Studio. All Rights Reserved.
#include "Assets/QuestAssetEditor.h"
#include "QuestBlueprint.h"
#include "QuestGraphSchema.h"
#include "Kismet2/KismetEditorUtilities.h"

FName FQuestAssetEditor::GetMainGraphName() const { return UQuestBlueprint::QuestGraphName; }
FName FQuestAssetEditor::GetEventGraphName() const { return UQuestBlueprint::QuestEventGraphName; }
TSubclassOf<UEdGraphSchema> FQuestAssetEditor::GetMainGraphSchema() const { return UQuestGraphSchema::StaticClass(); }

void FQuestAssetEditor::OnGraphAssetOpened()
{
	FKismetEditorUtilities::CompileBlueprint(GetBlueprintObj());
}
