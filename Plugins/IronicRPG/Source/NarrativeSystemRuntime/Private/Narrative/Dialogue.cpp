// Copyright Ironic Studio. All Rights Reserved.

#include "Narrative/Dialogue.h"
#include "Blueprints/DialogueBlueprintGeneratedClass.h"
#include "NarrativeSystemComponent.h"
#include "NarrativeRuntimeGraph.h"
#include "Nodes/NarrativeConditionalStartInfo.h"
#include "GameFramework/PlayerController.h"
#if WITH_EDITOR
#include "Engine/Blueprint.h"
#endif

UWorld* UDialogue::GetWorld() const
{
	return !HasAnyFlags(RF_ClassDefaultObject) && GetOuter() ? GetOuter()->GetWorld() : nullptr;
}

const UNarrativeRuntimeGraph* UDialogue::GetRuntimeGraph() const
{
	for (const UClass* Class = GetClass(); Class; Class = Class->GetSuperClass())
	{
		if (const UDialogueBlueprintGeneratedClass* DialogueClass = Cast<UDialogueBlueprintGeneratedClass>(Class))
		{
			if (DialogueClass->RuntimeGraph)
			{
				return DialogueClass->RuntimeGraph;
			}
		}
	}
	return nullptr;
}

TArray<FDialogueStartOption> UDialogue::GetDialogueStarts(TSubclassOf<UDialogue> DialogueClass)
{
	TArray<FDialogueStartOption> Result;
	const UDialogue* Definition = DialogueClass ? DialogueClass->GetDefaultObject<UDialogue>() : nullptr;
	const auto* Graph = Definition ? Definition->GetRuntimeGraph() : nullptr;
	if (!Graph) { return Result; }
	for (const auto& Node : Graph->ConditionalStarts)
	{
		if (const auto* Info = Node ? Cast<UNarrativeConditionalStartInfo>(Node->NodeInfo) : nullptr)
		{
			Result.Add({Info->StartId, Info->StartName});
		}
	}
	Result.Sort([](const FDialogueStartOption& A, const FDialogueStartOption& B) { return A.Name.LexicalLess(B.Name); });
	return Result;
}

UNarrativeSystemComponent* UDialogue::GetNarrativeComponent() const
{
	return GetTypedOuter<UNarrativeSystemComponent>();
}

APlayerController* UDialogue::GetPlayerController() const
{
	const UNarrativeSystemComponent* Component = GetNarrativeComponent();
	return Component ? Cast<APlayerController>(Component->GetOwner()) : nullptr;
}

AActor* UDialogue::GetPlayerActor() const
{
	APlayerController* Controller = GetPlayerController();
	AActor* Pawn = Controller ? Controller->GetPawn() : nullptr;
	return IsValid(Pawn) && !Pawn->IsActorBeingDestroyed() ? Pawn : nullptr;
}

AActor* UDialogue::GetSpeakerActor(FGuid SpeakerGuid) const
{
	const UNarrativeSystemComponent* Component = GetNarrativeComponent();
	return Component && Component->GetActiveDialogue() == this ? Component->GetSpeakerActor(SpeakerGuid) : nullptr;
}

AActor* UDialogue::GetCurrentSpeakerActor() const
{
	const UNarrativeSystemComponent* Component = GetNarrativeComponent();
	return Component && Component->GetActiveDialogue() == this ? Component->GetCurrentSpeakerActor() : nullptr;
}

AActor* UDialogue::GetDialogueSource() const
{
	const UNarrativeSystemComponent* Component = GetNarrativeComponent();
	return Component && Component->GetActiveDialogue() == this ? Component->GetDialogueSource() : nullptr;
}

#if WITH_EDITOR
void UDialogue::PostCDOCompiled(const FPostCDOCompiledContext& Context)
{
	Super::PostCDOCompiled(Context);
	// Reinstancing/duplication can copy old CDO defaults after CopyTermDefaultsToDefaultObject.
	if (!Context.bIsSkeletonOnly)
	{
		if (const UBlueprint* Source = Cast<UBlueprint>(GetClass()->ClassGeneratedBy)) { DialogueId = Source->GetBlueprintGuid(); }
	}
}

bool UDialogue::EnsureSpeakerGuids()
{
	TSet<FGuid> Seen;
	bool bNeedsRepair = false;
	for (const FSpeakerData& Speaker : Speakers)
	{
		bNeedsRepair |= !Speaker.SpeakerGuid.IsValid() || Seen.Contains(Speaker.SpeakerGuid);
		Seen.Add(Speaker.SpeakerGuid);
	}
	if (!bNeedsRepair)
	{
		return false;
	}
	Modify();
	Seen.Reset();
	for (FSpeakerData& Speaker : Speakers)
	{
		if (!Speaker.SpeakerGuid.IsValid() || Seen.Contains(Speaker.SpeakerGuid))
		{
			Speaker.SpeakerGuid = FGuid::NewGuid();
		}
		Seen.Add(Speaker.SpeakerGuid);
	}
	MarkPackageDirty();
	return true;
}

void UDialogue::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	EnsureSpeakerGuids();
	Super::PostEditChangeProperty(PropertyChangedEvent);
}
#endif
