// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "CoreMinimal.h"
#include "DataTypes/RPGId.h"
#include "UObject/Interface.h"
#include "DialogueQuestAcceptor.generated.h"

class APlayerController;
class AActor;

DECLARE_DELEGATE_TwoParams(FDialogueQuestAcceptance, bool, const FString&);

UINTERFACE(MinimalAPI, meta=(CannotImplementInterfaceInBlueprint))
class UDialogueQuestAcceptor : public UInterface
{
	GENERATED_BODY()
};

class NARRATIVESYSTEMRUNTIME_API IDialogueQuestAcceptor
{
	GENERATED_BODY()

public:
	// Completion may run synchronously. The returned delegate cancels only the associated uncommitted request.
	virtual FSimpleDelegate RequestDialogueQuest(FRPGId QuestId, APlayerController* Player, FDialogueQuestAcceptance Completion) = 0;
	// Scene provenance is independent of the player's quest context. Older acceptors can ignore it.
	virtual FSimpleDelegate RequestDialogueQuestFromSource(
		FRPGId QuestId, APlayerController* Player, AActor* SourceActor, FDialogueQuestAcceptance Completion)
	{ return RequestDialogueQuest(QuestId, Player, MoveTemp(Completion)); }
};
