// Copyright Ironic Studio. All Rights Reserved.
#include "Assets/QuestBlueprintFactory.h"
#include "Quest.h"
#include "QuestBlueprint.h"
#include "QuestGraphSchema.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Kismet2/BlueprintEditorUtils.h"

UQuestBlueprintFactory::UQuestBlueprintFactory()
{
	bCreateNew = true;
	bEditAfterNew = true;
	SupportedClass = UQuestBlueprint::StaticClass();
	ParentClass = UQuest::StaticClass();
}

bool UQuestBlueprintFactory::ConfigureProperties() { ParentClass = UQuest::StaticClass(); return true; }

UObject* UQuestBlueprintFactory::FactoryCreateNew(UClass*, UObject* Parent, FName Name, EObjectFlags Flags,
	UObject*, FFeedbackContext*, FName CallingContext)
{
	UBlueprint* Blueprint = FKismetEditorUtilities::CreateBlueprint(UQuest::StaticClass(), Parent, Name, BPTYPE_Normal,
		UQuestBlueprint::StaticClass(), UQuestBlueprintGeneratedClass::StaticClass(), CallingContext);
	if (Blueprint) { Blueprint->SetFlags(Flags); }
	return Blueprint;
}
