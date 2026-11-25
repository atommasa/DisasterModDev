// Copyright Ironic Studio. All Rights Reserved.


#include "Nodes/NarrativeBranchNodeInfo.h"
#include "Narrative/Dialogue.h"

UDialogue* UNarractiveCondition::GetDialogue() const
{
	return GetTypedOuter<UDialogue>();
}

UWorld* UNarractiveCondition::GetWorld() const
{
	if (UWorld* World = Super::GetWorld()) { return World; }
	const UDialogue* Dialogue = GetDialogue();
	return Dialogue ? Dialogue->GetWorld() : nullptr;
}

