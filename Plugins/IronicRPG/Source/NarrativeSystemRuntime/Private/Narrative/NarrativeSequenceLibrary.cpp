// Copyright Ironic Studio. All Rights Reserved.

#include "Narrative/NarrativeSequenceLibrary.h"
#include "NarrativeSystemComponent.h"
#include "LevelSequenceActor.h"
#include "LevelSequenceDirector.h"
#include "LevelSequencePlayer.h"

namespace
{
	ULevelSequencePlayer* ResolvePlayer(UObject* Context)
	{
		if (auto* Director = Cast<ULevelSequenceDirector>(Context)) { return Director->Player; }
		return Cast<ULevelSequencePlayer>(Context);
	}

	UNarrativeSystemComponent* ResolveComponent(ULevelSequencePlayer* Player)
	{
		const auto* SequenceActor = Player ? Player->GetTypedOuter<ALevelSequenceActor>() : nullptr;
		AActor* Owner = SequenceActor ? SequenceActor->GetOwner() : nullptr;
		if (!IsValid(Owner)) { return nullptr; }
		TInlineComponentArray<UNarrativeSystemComponent*> Components(Owner);
		for (auto* Component : Components)
		{
			// Exact player identity is checked by the receiving component before any presentation changes.
			if (IsValid(Component) && Component->GetActiveSequencePlayer() == Player) { return Component; }
		}
		return nullptr;
	}
}

bool UNarrativeSequenceLibrary::ShowDialogueSubtitle(UObject* SequenceContext, const FDialogueSequenceSubtitle& Subtitle)
{
	ULevelSequencePlayer* Player = ResolvePlayer(SequenceContext);
	UNarrativeSystemComponent* Component = ResolveComponent(Player);
	return Component && Component->PresentSequenceSubtitle(Player, Subtitle);
}

bool UNarrativeSequenceLibrary::ClearDialogueSubtitle(UObject* SequenceContext, FName SubtitleId)
{
	ULevelSequencePlayer* Player = ResolvePlayer(SequenceContext);
	UNarrativeSystemComponent* Component = ResolveComponent(Player);
	return Component && Component->ClearSequenceSubtitle(Player, SubtitleId);
}

bool UNarrativeSequenceLibrary::RegisterSubtitleSection(ULevelSequencePlayer* Player, FGuid Handle, FGuid SectionKey,
	uint32 SequenceId, int32 Priority, const FDialogueSequenceSubtitle& Subtitle)
{
	UNarrativeSystemComponent* Component = ResolveComponent(Player);
	return Component && Component->RegisterSubtitleSection(Player, Handle, SectionKey, SequenceId, Priority, Subtitle);
}

void UNarrativeSequenceLibrary::UnregisterSubtitleSection(ULevelSequencePlayer* Player, FGuid Handle)
{
	if (UNarrativeSystemComponent* Component = ResolveComponent(Player)) { Component->UnregisterSubtitleSection(Player, Handle); }
}
