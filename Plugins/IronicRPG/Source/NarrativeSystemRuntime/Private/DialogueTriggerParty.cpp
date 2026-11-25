// Copyright Ironic Studio. All Rights Reserved.
#include "DialogueTrigger.h"

#include "CharacterSubsystem.h"
#include "Characters/BaseCharacter.h"
#include "Characters/Components/CombatComponent.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "NarrativeSystemComponent.h"
#include "Narrative/Dialogue.h"
#include "Narrative/DialogueSubsystem.h"
#include "Engine/GameInstance.h"
#include "UI/LoadingPresentationProvider.h"
#include "Misc/ScopeExit.h"

DEFINE_LOG_CATEGORY_STATIC(LogDialogueParty, Log, All);

namespace
{
	TRPGCoroutine<> PrepareParty(
		UCharacterSubsystem* Characters, TArray<FRPGId> Party, const FTransform SpawnTransform,
		TFunction<bool()> CanCommit, TFunction<void(bool)> Completion)
	{
		const auto Result = co_await Characters->SpawnNewPartyMembersCoreAsync(MoveTemp(Party), SpawnTransform.GetLocation(),
			SpawnTransform.Rotator(), ESpawnPartyMode::KeepControlSameCharacter, CanCommit, false);
		Completion(Result.IsSuccess());
	}
}

void ADialogueTrigger::RequestStartDialogue(APlayerController* PlayerController)
{
	RequestStartDialogue(PlayerController, nullptr);
}

void ADialogueTrigger::RequestStartDialogue(APlayerController* PlayerController, APawn* OverlappingPawn)
{
	FSimpleDelegate ReleasePresentation = ILoadingPresentationProvider::RetainFor(this);
	const TWeakObjectPtr<APlayerController> WeakPlayer(PlayerController);
	const TWeakObjectPtr<ADialogueTrigger> WeakTrigger(this);
	const TWeakObjectPtr<APawn> WeakPawn(OverlappingPawn);
	const bool bFromOverlap = OverlappingPawn != nullptr;
	const TWeakObjectPtr<UClass> WeakDialogue(DialogueClass.Get());
	const auto IsCurrent = [WeakTrigger, WeakPlayer, WeakPawn, WeakDialogue, bFromOverlap]()
	{
		const ADialogueTrigger* Trigger = WeakTrigger.Get();
		const APlayerController* Player = WeakPlayer.Get();
		const APawn* Pawn = WeakPawn.Get();
		return Trigger && Player && WeakDialogue.IsValid() && Trigger->DialogueClass == WeakDialogue.Get() &&
			(!bFromOverlap || (Pawn && Player->GetPawn() == Pawn && Trigger->bEnableOverlapTrigger && Trigger->EnteredPlayers.Contains(WeakPawn)));
	};
	FDialogueStartSelection Selection;
	Selection.Mode = StartMode;
	Selection.StartId = StartId;
	PrepareDialogueParty(PlayerController, [WeakTrigger, WeakPlayer, Selection, IsCurrent,
		ReleasePresentation = MoveTemp(ReleasePresentation)](bool bPrepared)
	{
		ON_SCOPE_EXIT { ReleasePresentation.ExecuteIfBound(); };
		if (!IsCurrent()) { return; }
		if (bPrepared)
		{
			WeakTrigger->TryStartDialogueWithSelection(WeakPlayer.Get(), Selection);
		}
		else
		{
			UE_LOG(LogDialogueParty, Warning, TEXT("%s could not prepare its required party speakers."), *GetNameSafe(WeakTrigger.Get()));
		}
	}, IsCurrent);
}

void ADialogueTrigger::PrepareDialoguePartyRoster(APlayerController* PlayerController, TFunction<void(bool)> Completion,
	TFunction<bool()> IsRequestCurrent)
{
	UWorld* World = GetWorld();
	if (!DialogueClass || bPreparingDialogueParty || bDialogueTriggerEndedPlay || IsActorBeingDestroyed() || !World || !World->IsGameWorld() ||
		World->bIsTearingDown || !IsValid(PlayerController) || PlayerController->GetWorld() != World || !PlayerController->IsLocalController() ||
		(IsRequestCurrent && !IsRequestCurrent()))
	{
		Completion(false);
		return;
	}

	UCharacterSubsystem* Characters = GetCharacters();
	const TArray<FRPGId> Original = Characters ? Characters->GetPartyMembers() : TArray<FRPGId>();
	TArray<FRPGId> Party = Original;
	TSet<FRPGId> ProtectedSpeakers;
	TSet<int32> ReplacedSlots;
	bool bNeedsPreparation = false;
	ABaseCharacter* PlayerCharacter = Characters ? Characters->GetPlayerCharacter() : nullptr;
	const int32 PlayerSlot = PlayerCharacter ? Original.IndexOfByKey(PlayerCharacter->GetId()) : INDEX_NONE;

	// Resolve explicit replacements against the original roster. Apply additions after reserving those slots.
	for (const auto& Binding : SpeakerBindings)
	{
		if (Binding.Source != EDialogueSpeakerBindingSource::PartyMember) { continue; }
		const FRPGId Id = ResolvePartyCharacterId(Binding);
		ABaseCharacter* Member = Characters && Id.IsValid() ? Characters->GetPartyMemberInstanceById(Id) : nullptr;
		if (IsValid(Member) && !Member->IsActorBeingDestroyed() && Member->GetWorld() == World && Member->GetId() == Id)
		{
			ProtectedSpeakers.Add(Id);
			continue;
		}
		if (Binding.IfMissing == EDialogueMissingPartyMember::LeaveUnbound) { continue; }
		if (!Id.IsValid() || !PlayerCharacter || PlayerController->GetPawn() != PlayerCharacter || !Original.IsValidIndex(PlayerSlot))
		{
			Completion(false);
			return;
		}
		ProtectedSpeakers.Add(Id);
		bNeedsPreparation = true;
		if (Original.Contains(Id) || Binding.IfMissing == EDialogueMissingPartyMember::AddToParty) { continue; }
		const int32 Slot = Binding.PartySlot > 0 ? Binding.PartySlot - 1 : INDEX_NONE;
		const int32 ReservedSlot = Party.IndexOfByKey(Id);
		if (!Original.IsValidIndex(Slot) || Slot == PlayerSlot || (ReplacedSlots.Contains(Slot) && Party[Slot] != Id) ||
			(ReservedSlot != INDEX_NONE && ReservedSlot != Slot))
		{
			Completion(false);
			return;
		}
		ReplacedSlots.Add(Slot);
		Party[Slot] = Id;
	}

	if (!bNeedsPreparation)
	{
		Completion(true);
		return;
	}
	for (const auto& Binding : SpeakerBindings)
	{
		if (Binding.Source != EDialogueSpeakerBindingSource::PartyMember || Binding.IfMissing != EDialogueMissingPartyMember::AddToParty)
		{ continue; }
		const FRPGId Id = ResolvePartyCharacterId(Binding);
		if (Party.Contains(Id) || Original.Contains(Id)) { continue; }
		const int32 Empty = Party.IndexOfByPredicate([](const FRPGId& Member) { return !Member.IsValid(); });
		if (Empty != INDEX_NONE) { Party[Empty] = Id; }
		else if (Party.Num() < Characters->GetMaxPartyMembers()) { Party.Add(Id); }
		else
		{
			Completion(false);
			return;
		}
	}
	for (const FRPGId& Id : ProtectedSpeakers)
	{
		if (!Party.Contains(Id))
		{
			Completion(false);
			return;
		}
	}

	const TWeakObjectPtr<ADialogueTrigger> WeakTrigger(this);
	const TWeakObjectPtr<APlayerController> WeakPlayer(PlayerController);
	const TWeakObjectPtr<UCharacterSubsystem> WeakCharacters(Characters);
	const TWeakObjectPtr<UWorld> WeakWorld(World);
	const TWeakObjectPtr<ABaseCharacter> WeakPawn(PlayerCharacter);
	const TWeakObjectPtr<UClass> WeakDialogue(DialogueClass.Get());
	auto CanCommit = [WeakTrigger, WeakPlayer, WeakCharacters, WeakWorld, WeakPawn, WeakDialogue, Original, IsRequestCurrent]()
	{
		const ADialogueTrigger* Trigger = WeakTrigger.Get();
		const APlayerController* Player = WeakPlayer.Get();
		const UCharacterSubsystem* CurrentCharacters = WeakCharacters.Get();
		const UWorld* CurrentWorld = WeakWorld.Get();
		const ABaseCharacter* Pawn = WeakPawn.Get();
		const auto* Narrative = Player ? Player->FindComponentByClass<UNarrativeSystemComponent>() : nullptr;
		const UGameInstance* Game = CurrentWorld ? CurrentWorld->GetGameInstance() : nullptr;
		const UDialogueSubsystem* Progress = Game ? Game->GetSubsystem<UDialogueSubsystem>() : nullptr;
		return Trigger && !Trigger->bDialogueTriggerEndedPlay && !Trigger->IsActorBeingDestroyed() &&
			WeakDialogue.IsValid() && Trigger->DialogueClass == WeakDialogue.Get() &&
			CurrentWorld && !CurrentWorld->bIsTearingDown && !CurrentWorld->IsBeingCleanedUp() && Trigger->GetWorld() == CurrentWorld &&
			Player && !Player->IsActorBeingDestroyed() && Player->GetWorld() == CurrentWorld && Player->IsLocalController() &&
			Narrative && !Narrative->IsDialogueActive() && (!Progress || Progress->IsReadyForDialogue()) &&
			CurrentCharacters && Pawn && !Pawn->IsActorBeingDestroyed() &&
			Player->GetPawn() == Pawn && CurrentCharacters->GetPartyMembers() == Original && (!IsRequestCurrent || IsRequestCurrent());
	};
	if (!CanCommit())
	{
		Completion(false);
		return;
	}

	Party.RemoveAll([](const FRPGId& Id) { return !Id.IsValid(); });
	bPreparingDialogueParty = true;
	// Spawn next to the player while keeping existing actors in place until the Dialogue applies its points.
	[[maybe_unused]] const auto Task = PrepareParty(Characters, MoveTemp(Party), PlayerCharacter->GetActorTransform(), MoveTemp(CanCommit),
		[WeakTrigger, Completion = MoveTemp(Completion)](bool bPrepared)
		{
			if (ADialogueTrigger* Trigger = WeakTrigger.Get()) { Trigger->bPreparingDialogueParty = false; }
			Completion(bPrepared);
		});
}

namespace
{
	TRPGCoroutine<> SpawnSceneSpeaker(UCharacterSubsystem* Characters, FDialogueSpeakerBinding Binding, FTransform Pose,
		TFunction<void(ABaseCharacter*)> Completion)
	{
		const auto Result = co_await Characters->SpawnSceneCharacterAsync(Binding.SpawnCharacterId, Binding.SpawnCharacterClass,
			Pose.GetLocation(), Pose.Rotator());
		Completion(Result.IsSuccess() ? Result.Value : nullptr);
	}
}

void ADialogueTrigger::PrepareDialogueParty(APlayerController* Player, TFunction<void(bool)> Completion, TFunction<bool()> IsCurrent)
{
	if (bPreparingSceneSpeakers) { Completion(false); return; }
	const TWeakObjectPtr<ADialogueTrigger> WeakThis(this);
	const TWeakObjectPtr<APlayerController> WeakPlayer(Player);
	PrepareDialoguePartyRoster(Player, [WeakThis, WeakPlayer, Completion = MoveTemp(Completion), IsCurrent](bool bReady) mutable
	{
		auto* Trigger = WeakThis.Get();
		if (!bReady || !Trigger || Trigger->bPreparingSceneSpeakers) { Completion(false); return; }
		Trigger->bPreparingSceneSpeakers = true;
		Trigger->PrepareSceneSpeakers(WeakPlayer.Get(), [WeakThis, Completion = MoveTemp(Completion)](bool bSuccess)
		{
			if (auto* Current = WeakThis.Get()) { Current->bPreparingSceneSpeakers = false; }
			Completion(bSuccess);
		}, IsCurrent);
	}, IsCurrent);
}

void ADialogueTrigger::PrepareSceneSpeakers(APlayerController* Player, TFunction<void(bool)> Completion,
	TFunction<bool()> IsCurrent, int32 Index)
{
	if (bDialogueTriggerEndedPlay || IsActorBeingDestroyed() || !IsValid(Player) || Player->GetWorld() != GetWorld() ||
		(IsCurrent && !IsCurrent())) { Completion(false); return; }
	for (; Index < SpeakerBindings.Num(); ++Index)
	{
		const auto Binding = SpeakerBindings[Index];
		if (Binding.Source != EDialogueSpeakerBindingSource::SceneActor ||
			Binding.MissingSceneActor != EDialogueSceneMissingPolicy::SpawnIfMissing) { continue; }
		AActor* Existing = GetBoundSpeakerActor(Binding.SpeakerGuid, Player);
		if (Existing)
		{
			auto* Combat = Existing->FindComponentByClass<UCombatComponent>();
			if (Combat && Combat->IsCharacterDead()) { Completion(false); return; }
			continue;
		}
		// An explicit or previously generated reference is never an invitation to respawn a lost actor.
		if (!Binding.Actor.IsNull() || GeneratedSceneSpeakers.Contains(Binding.SpeakerGuid) || !Binding.SpeakerGuid.IsValid() ||
			!Binding.SpawnCharacterId.IsValid() || !GetCharacters()) { Completion(false); return; }
		FTransform Pose = GetActorTransform();
		if (!Binding.StartPoint.IsNone() && !TryGetPointTransform(Binding.StartPoint, Pose)) { Completion(false); return; }
		const TWeakObjectPtr<ADialogueTrigger> WeakThis(this);
		const TWeakObjectPtr<APlayerController> WeakPlayer(Player);
		const TWeakObjectPtr<UClass> ExpectedClass(DialogueClass.Get());
		SpawnSceneSpeaker(GetCharacters(), Binding, Pose,
			[WeakThis, WeakPlayer, ExpectedClass, Binding, Index, Completion = MoveTemp(Completion), IsCurrent](ABaseCharacter* Spawned) mutable
			{
				auto* Trigger = WeakThis.Get();
				const bool bCurrent = Trigger && !Trigger->bDialogueTriggerEndedPlay && !Trigger->IsActorBeingDestroyed() &&
					Trigger->DialogueClass == ExpectedClass.Get() && WeakPlayer.IsValid() &&
					Trigger->SpeakerBindings.IsValidIndex(Index) && Trigger->SpeakerBindings[Index].SpeakerGuid == Binding.SpeakerGuid &&
					Trigger->SpeakerBindings[Index].Source == EDialogueSpeakerBindingSource::SceneActor &&
					Trigger->SpeakerBindings[Index].StartPoint == Binding.StartPoint &&
					WeakPlayer->GetWorld() == Trigger->GetWorld() &&
					Trigger->SpeakerBindings[Index].Actor.IsNull() && Trigger->SpeakerBindings[Index].SpawnCharacterId == Binding.SpawnCharacterId &&
					Trigger->SpeakerBindings[Index].SpawnCharacterClass == Binding.SpawnCharacterClass &&
					Trigger->SpeakerBindings[Index].MissingSceneActor == EDialogueSceneMissingPolicy::SpawnIfMissing && (!IsCurrent || IsCurrent());
				if (!bCurrent || !IsValid(Spawned) || Spawned->GetWorld() != Trigger->GetWorld())
				{
					if (IsValid(Spawned)) { Spawned->Destroy(); }
					Completion(false); return;
				}
				Trigger->GeneratedSceneSpeakers.Add(Binding.SpeakerGuid, Spawned);
				Trigger->PrepareSceneSpeakers(WeakPlayer.Get(), MoveTemp(Completion), IsCurrent, Index + 1);
			});
		return;
	}
	Completion(true);
}
