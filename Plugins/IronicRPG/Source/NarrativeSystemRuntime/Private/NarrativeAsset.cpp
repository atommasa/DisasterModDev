// Copyright Ironic Studio. All Rights Reserved.


#include "NarrativeAsset.h"
#include "UObject/ObjectSaveContext.h"

FName UDialogueBlueprint::DialogueGraphName(TEXT("DialogueGraph"));
FName UDialogueBlueprint::DialogueEventGraphName(TEXT("DialogueEventGraph"));

void UNarrativeBlueprintBase::PreSave(FObjectPreSaveContext SaveContext)
{
	if (_OnPreSaveListener)
	{
		_OnPreSaveListener();
	}
	Super::PreSave(SaveContext);
}

void UNarrativeBlueprintBase::GetTypeActions(FBlueprintActionDatabaseRegistrar& ActionRegistrar) const
{
	Super::GetTypeActions(ActionRegistrar);

}
