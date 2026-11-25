// Copyright Ironic Studio. All Rights Reserved.


#include "Nodes/NarrativeNodeInfo.h"
#include "Narrative/Dialogue.h"

UDialogue* UNarrativeNodeInfo::GetDialogue() const
{
	return GetTypedOuter<UDialogue>();
}

UWorld* UNarrativeNodeInfo::GetWorld() const
{
	const UDialogue* Dialogue = GetDialogue();
	return Dialogue ? Dialogue->GetWorld() : nullptr;
}

#if WITH_EDITOR
void UNarrativeNodeInfo::PostEditChangeChainProperty(FPropertyChangedChainEvent& PropertyChangedChainEvent)
{
	PostEditChangeProperty(PropertyChangedChainEvent);
}

void UNarrativeNodeInfo::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	Super::PostEditChangeProperty(PropertyChangedEvent);
	OnNodeInfoPropertyChanged.Broadcast();
}

void UNarrativeNodeInfo::PostEditUndo()
{
	Super::PostEditUndo();
	OnNodeInfoPropertyChanged.Broadcast();
}
#endif // WITH_EDITOR
