// Copyright Ironic Studio. All Rights Reserved.

#include "DialogueTrigger.h"
#include "Narrative/Dialogue.h"
#include "Components/SceneComponent.h"
#include "Components/BoxComponent.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "NarrativeSystemComponent.h"
#include "Engine/World.h"
#include "Engine/GameInstance.h"
#include "CharacterSubsystem.h"
#include "Characters/BaseCharacter.h"

ADialogueTrigger::ADialogueTrigger()
{
	PrimaryActorTick.bCanEverTick = false;
	USceneComponent* SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SetRootComponent(SceneRoot);
	TriggerVolume = CreateDefaultSubobject<UBoxComponent>(TEXT("TriggerVolume"));
	TriggerVolume->SetupAttachment(SceneRoot);
	TriggerVolume->InitBoxExtent(FVector(200.0f, 200.0f, 100.0f));
	TriggerVolume->SetCollisionObjectType(ECC_WorldDynamic);
	TriggerVolume->SetCollisionResponseToAllChannels(ECR_Ignore);
	TriggerVolume->SetCollisionResponseToChannel(ECC_Pawn, ECR_Overlap);
	TriggerVolume->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	TriggerVolume->SetGenerateOverlapEvents(false);
	TriggerVolume->SetCanEverAffectNavigation(false);
	TriggerVolume->SetVisibility(false);
#if WITH_EDITORONLY_DATA
	SceneRoot->bVisualizeComponent = true;
#endif
}

void ADialogueTrigger::OnConstruction(const FTransform& Transform)
{
	Super::OnConstruction(Transform);
	ApplyOverlapSettings();
#if WITH_EDITOR
	TSet<FName> Names;
	TSet<FName> Taken;
	for (const FDialogueScenePoint& Point : Points) { if (!Point.PointName.IsNone()) { Taken.Add(Point.PointName); } }
	int32 Next = 1;
	for (FDialogueScenePoint& Point : Points)
	{
		if (Point.PointName.IsNone() || Names.Contains(Point.PointName))
		{
			do { Point.PointName = FName(*FString::Printf(TEXT("Point_%d"), Next++)); }
			while (Taken.Contains(Point.PointName));
			Taken.Add(Point.PointName);
		}
		Names.Add(Point.PointName);
	}
	RefreshSpeakerBindings();
#endif
}

void ADialogueTrigger::BeginPlay()
{
	bDialogueTriggerEndedPlay = false;
	Super::BeginPlay();
	if (!TriggerVolume) { return; }
	TriggerVolume->OnComponentBeginOverlap.AddDynamic(this, &ADialogueTrigger::HandleVolumeBeginOverlap);
	TriggerVolume->OnComponentEndOverlap.AddDynamic(this, &ADialogueTrigger::HandleVolumeEndOverlap);
	ApplyOverlapSettings();
}

void ADialogueTrigger::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	bDialogueTriggerEndedPlay = true;
	if (TriggerVolume)
	{
		TriggerVolume->OnComponentBeginOverlap.RemoveDynamic(this, &ADialogueTrigger::HandleVolumeBeginOverlap);
		TriggerVolume->OnComponentEndOverlap.RemoveDynamic(this, &ADialogueTrigger::HandleVolumeEndOverlap);
	}
	EnteredPlayers.Reset();
	Super::EndPlay(EndPlayReason);
}

void ADialogueTrigger::SetOverlapTriggerEnabled(bool bEnabled)
{
	if (bEnableOverlapTrigger == bEnabled) { return; }
	bEnableOverlapTrigger = bEnabled;
	EnteredPlayers.Reset();
	ApplyOverlapSettings();
}

void ADialogueTrigger::ApplyOverlapSettings()
{
	if (!TriggerVolume) { return; }
	TriggerVolume->SetVisibility(bEnableOverlapTrigger);
	if (!bEnableOverlapTrigger) { EnteredPlayers.Reset(); }
	TriggerVolume->SetGenerateOverlapEvents(bEnableOverlapTrigger);
	TriggerVolume->SetCollisionEnabled(bEnableOverlapTrigger ? ECollisionEnabled::QueryOnly : ECollisionEnabled::NoCollision);
	if (bEnableOverlapTrigger && HasActorBegunPlay())
	{
		TArray<AActor*> Overlapping;
		TriggerVolume->GetOverlappingActors(Overlapping, APawn::StaticClass());
		for (AActor* Actor : Overlapping) { HandlePlayerEntry(Actor); }
	}
}

bool ADialogueTrigger::TryStartDialogue(APlayerController* PlayerController)
{
	FDialogueStartSelection Selection;
	Selection.Mode = StartMode;
	Selection.StartId = StartId;
	return TryStartDialogueWithSelection(PlayerController, Selection);
}

bool ADialogueTrigger::TryStartDialogueWithSelection(APlayerController* PlayerController, FDialogueStartSelection Selection)
{
	FGuid PlaybackId;
	return TryStartDialogueWithSelection(PlayerController, Selection, PlaybackId);
}

bool ADialogueTrigger::TryStartDialogueWithSelection(
	APlayerController* PlayerController, FDialogueStartSelection Selection, FGuid& OutPlaybackId)
{
	OutPlaybackId.Invalidate();
	if (!DialogueClass || bDialogueTriggerEndedPlay || IsActorBeingDestroyed() || !GetWorld() || !GetWorld()->IsGameWorld() ||
		!IsValid(PlayerController) ||
		PlayerController->IsActorBeingDestroyed() || PlayerController->GetWorld() != GetWorld() || !PlayerController->IsLocalController())
	{
		return false;
	}
	UNarrativeSystemComponent* Narrative = PlayerController->FindComponentByClass<UNarrativeSystemComponent>();
	if (!IsValid(Narrative)) { return false; }
	TArray<AActor*> PartyMembers;
	if (UCharacterSubsystem* Characters = GetCharacters())
	{
		for (const FRPGId& Id : Characters->GetPartyMembers())
		{
			ABaseCharacter* Member = Id.IsValid() ? Characters->GetPartyMemberInstanceById(Id) : nullptr;
			if (IsValid(Member) && Member->GetId() == Id) { PartyMembers.AddUnique(Member); }
		}
	}
	FDialogueStartContext Context = BuildStartContext(PlayerController, PartyMembers);
	for (const auto& Binding : SpeakerBindings)
	{
		if (Binding.Source == EDialogueSpeakerBindingSource::PartyMember && Binding.IfMissing != EDialogueMissingPartyMember::LeaveUnbound &&
			!Context.SpeakerActors.Contains(Binding.SpeakerGuid))
		{
			return false;
		}
	}
	Context.StartSelection = Selection;
	return Narrative->BeginDialogueWithContext(DialogueClass, Context, OutPlaybackId);
}

void ADialogueTrigger::HandlePlayerEntry(AActor* Actor)
{
	if (!bEnableOverlapTrigger || !HasActorBegunPlay() || IsActorBeingDestroyed()) { return; }
	APawn* Pawn = Cast<APawn>(Actor);
	APlayerController* Controller = IsValid(Pawn) ? Cast<APlayerController>(Pawn->GetController()) : nullptr;
	if (!IsValid(Controller) || Controller->GetPawn() != Pawn || !Controller->IsLocalController()) { return; }
	for (auto It = EnteredPlayers.CreateIterator(); It; ++It)
	{
		if (!It->IsValid()) { It.RemoveCurrent(); }
	}
	if (EnteredPlayers.Contains(Pawn)) { return; }
	// Record entry before synchronous presentation callbacks can finish or cancel playback.
	EnteredPlayers.Add(Pawn);
	RequestStartDialogue(Controller, Pawn);
}

void ADialogueTrigger::HandleVolumeBeginOverlap(UPrimitiveComponent* Component, AActor* OtherActor, UPrimitiveComponent* OtherComponent,
	int32 OtherBodyIndex, bool bFromSweep, const FHitResult& SweepResult)
{
	HandlePlayerEntry(OtherActor);
}

void ADialogueTrigger::HandleVolumeEndOverlap(UPrimitiveComponent* Component, AActor* OtherActor, UPrimitiveComponent* OtherComponent, int32 OtherBodyIndex)
{
	if (APawn* Pawn = Cast<APawn>(OtherActor))
	{
		// A pawn may have multiple overlapping primitives; only leaving with the last one resets entry.
		if (!TriggerVolume->IsOverlappingActor(Pawn)) { EnteredPlayers.Remove(Pawn); }
	}
}

AActor* ADialogueTrigger::GetBoundSpeakerActor(FGuid SpeakerGuid, APlayerController* PlayerController) const
{
	if (!SpeakerGuid.IsValid())
	{
		return nullptr;
	}
	const FDialogueSpeakerBinding* Binding = SpeakerBindings.FindByPredicate([SpeakerGuid](const FDialogueSpeakerBinding& Item)
	{
		return Item.SpeakerGuid == SpeakerGuid;
	});
	if (!Binding) { return nullptr; }
	TArray<AActor*> PartyMembers;
	if (Binding->Source == EDialogueSpeakerBindingSource::PartyMember)
	{
		if (UCharacterSubsystem* Characters = GetCharacters())
		{
			PartyMembers.Add(Characters->GetPartyMemberInstanceById(ResolvePartyCharacterId(*Binding)));
		}
	}
	return ResolveSpeakerActor(*Binding, PartyMembers, PlayerController);
}

UCharacterSubsystem* ADialogueTrigger::GetCharacters() const
{
	UGameInstance* Game = GetWorld() ? GetWorld()->GetGameInstance() : nullptr;
	return Game ? Game->GetSubsystem<UCharacterSubsystem>() : nullptr;
}

FRPGId ADialogueTrigger::ResolvePartyCharacterId(const FDialogueSpeakerBinding& Binding) const
{
	if (Binding.PartyCharacterId.IsValid()) { return Binding.PartyCharacterId; }
	const UDialogue* Definition = DialogueClass ? DialogueClass->GetDefaultObject<UDialogue>() : nullptr;
	const FSpeakerData* Speaker = Definition ? Definition->Speakers.FindByPredicate([&Binding](const FSpeakerData& Candidate)
	{
		return Candidate.SpeakerGuid == Binding.SpeakerGuid && Candidate.SpeakerSource == ESpeakerSource::CharacterId;
	}) : nullptr;
	return Speaker ? Speaker->SpeakerId : FRPGId();
}

AActor* ADialogueTrigger::ResolveSpeakerActor(
	const FDialogueSpeakerBinding& Binding, const TArray<AActor*>& PartyMembers, const APlayerController* PlayerController) const
{
	auto IsSceneActor = [this](AActor* Actor)
	{
		return IsValid(Actor) && !Actor->IsActorBeingDestroyed() && Actor->GetWorld() == GetWorld();
	};
	if (Binding.Source == EDialogueSpeakerBindingSource::SceneActor)
	{
		const auto* Generated = GeneratedSceneSpeakers.Find(Binding.SpeakerGuid);
		AActor* Actor = Binding.Actor.IsNull() && Generated ? Generated->Get() : Binding.Actor.Get();
		return IsSceneActor(Actor) ? Actor : nullptr;
	}
	if (Binding.Source == EDialogueSpeakerBindingSource::PlayerPawn)
	{
		AActor* Pawn = IsValid(PlayerController) && PlayerController->GetWorld() == GetWorld() ? PlayerController->GetPawn().Get() : nullptr;
		return IsSceneActor(Pawn) ? Pawn : nullptr;
	}

	const FRPGId Id = ResolvePartyCharacterId(Binding);
	if (!Id.IsValid()) { return nullptr; }
	for (AActor* Actor : PartyMembers)
	{
		if (IsSceneActor(Actor))
		{
			if (const ABaseCharacter* Character = Cast<ABaseCharacter>(Actor); Character && Character->GetId() == Id) { return Actor; }
		}
	}
	return nullptr;
}

void ADialogueTrigger::RefreshSpeakerBindings()
{
#if WITH_EDITOR
	if (IsTemplate() || !GetWorld() || GetWorld()->IsGameWorld()) { return; }
	UDialogue* Definition = DialogueClass ? DialogueClass->GetDefaultObject<UDialogue>() : nullptr;
	if (Definition)
	{
		Definition->EnsureSpeakerGuids();
	}
	TArray<FDialogueSpeakerBinding> Updated;
	if (Definition)
	{
		for (const FSpeakerData& Speaker : Definition->Speakers)
		{
			FDialogueSpeakerBinding& Binding = Updated.AddDefaulted_GetRef();
			Binding.SpeakerGuid = Speaker.SpeakerGuid;
			Binding.SpeakerName = Speaker.GetSpeakerDisplayName();
			if (Speaker.SpeakerGuid.IsValid())
			{
				const FDialogueSpeakerBinding* Previous = SpeakerBindings.FindByPredicate([&Speaker](const FDialogueSpeakerBinding& Item)
				{
					return Item.SpeakerGuid == Speaker.SpeakerGuid;
				});
				if (Previous)
				{
					Binding.Source = Previous->Source;
					Binding.Actor = Previous->Actor;
					Binding.MissingSceneActor = Previous->MissingSceneActor;
					Binding.SpawnCharacterId = Previous->SpawnCharacterId;
					Binding.SpawnCharacterClass = Previous->SpawnCharacterClass;
					Binding.PartyCharacterId = Previous->PartyCharacterId;
					Binding.IfMissing = Previous->IfMissing;
					Binding.PartySlot = Previous->PartySlot;
					Binding.StartPoint = Previous->StartPoint;
					Binding.bStageForEntrance = Previous->bStageForEntrance;
				}
			}
		}
	}
	bool bChanged = Updated.Num() != SpeakerBindings.Num();
	for (int32 Index = 0; !bChanged && Index < Updated.Num(); ++Index)
	{
		bChanged = Updated[Index].SpeakerGuid != SpeakerBindings[Index].SpeakerGuid ||
			!Updated[Index].SpeakerName.EqualTo(SpeakerBindings[Index].SpeakerName) || Updated[Index].Actor != SpeakerBindings[Index].Actor;
	}
	if (!bChanged) { return; }
	Modify();
	SpeakerBindings = MoveTemp(Updated);
	OnSpeakerBindingsChanged.Broadcast();
#endif
}

#if WITH_EDITOR
void ADialogueTrigger::PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent)
{
	if (PropertyChangedEvent.GetPropertyName() == GET_MEMBER_NAME_CHECKED(ADialogueTrigger, DialogueClass))
	{
		RefreshSpeakerBindings();
	}
	if (PropertyChangedEvent.GetPropertyName() == GET_MEMBER_NAME_CHECKED(ADialogueTrigger, bEnableOverlapTrigger))
	{
		ApplyOverlapSettings();
	}
	Super::PostEditChangeProperty(PropertyChangedEvent);
}

void ADialogueTrigger::PostEditUndo()
{
	Super::PostEditUndo();
	ApplyOverlapSettings();
	RefreshSpeakerBindings();
}
#endif


bool ADialogueTrigger::TryGetPointTransform(FName Name, FTransform& WorldTransform) const
{
	WorldTransform = FTransform::Identity;
	if (Name.IsNone()) { return false; }
	const FDialogueScenePoint* Found = nullptr;
	for (const FDialogueScenePoint& Point : Points)
	{
		if (Point.PointName != Name) { continue; }
		if (Found) { return false; }
		Found = &Point;
	}
	if (!Found || Found->RelativeTransform.ContainsNaN()) { return false; }
	WorldTransform = Found->RelativeTransform * GetActorTransform();
	return !WorldTransform.ContainsNaN();
}

TArray<FString> ADialogueTrigger::GetPointNames() const
{
	TArray<FString> Names{ TEXT("None") };
	for (const FDialogueScenePoint& Point : Points)
	{
		FTransform Pose;
		if (TryGetPointTransform(Point.PointName, Pose)) { Names.AddUnique(Point.PointName.ToString()); }
	}
	return Names;
}

FDialogueStartContext ADialogueTrigger::BuildStartContext(APlayerController* PlayerController, const TArray<AActor*>& PartyMembers) const
{
	FDialogueStartContext Context;
	Context.SourceActor = const_cast<ADialogueTrigger*>(this);
	Context.CameraActors = CameraBindings;
	for (const auto& Reference : AdditionalParticipants)
	{
		AActor* Actor = Reference.Get();
		if (IsValid(Actor) && !Actor->IsActorBeingDestroyed() && Actor->GetWorld() == GetWorld())
		{
			Context.AdditionalParticipants.AddUnique(Reference);
		}
	}
	for (const FDialogueScenePoint& Point : Points)
	{
		FTransform Pose;
		if (TryGetPointTransform(Point.PointName, Pose)) { Context.Points.Add(Point.PointName, Pose); }
	}
	TSet<AActor*> Assigned;
	TSet<FName> UsedPoints;
	auto Assign = [&](AActor* Actor, FName PointName)
	{
		if (!IsValid(Actor) || Actor->IsActorBeingDestroyed() || Actor->GetWorld() != GetWorld() || Assigned.Contains(Actor)) { return false; }
		// Explicit actors remain reserved even when their optional point is unassigned.
		Assigned.Add(Actor);
		const FTransform* Pose = Context.Points.Find(PointName);
		if (!Pose || UsedPoints.Contains(PointName))
		{
			if (!PointName.IsNone()) { UE_LOG(LogTemp, Warning, TEXT("Dialogue point '%s' is missing, invalid or already occupied on %s."), *PointName.ToString(), *GetName()); }
			return false;
		}
		UsedPoints.Add(PointName);
		FDialogueActorPlacement& Placement = Context.Placements.AddDefaulted_GetRef();
		Placement.Actor = Actor;
		Placement.WorldTransform = *Pose;
		const FDialogueScenePoint* Point = Points.FindByPredicate([PointName](const auto& Item) { return Item.PointName == PointName; });
		Placement.RotationMode = Point->RotationMode;
		return true;
	};
	Assign(IsValid(PlayerController) ? PlayerController->GetPawn().Get() : nullptr, PlayerStartPoint);
	for (const FDialogueSpeakerBinding& Binding : SpeakerBindings)
	{
		if (!Binding.SpeakerGuid.IsValid()) { continue; }
		if (AActor* Actor = ResolveSpeakerActor(Binding, PartyMembers, PlayerController))
		{
			Context.SpeakerActors.Add(Binding.SpeakerGuid, Actor);
			if (Binding.bStageForEntrance && Binding.Source != EDialogueSpeakerBindingSource::PlayerPawn)
			{
				Context.SpeakersStagedAtStart.AddUnique(Binding.SpeakerGuid);
			}
			Assign(Actor, Binding.StartPoint);
		}
	}
	int32 Slot = 0;
	for (AActor* Actor : PartyMembers)
	{
		if (!IsValid(Actor) || Actor->GetWorld() != GetWorld() || Assigned.Contains(Actor)) { continue; }
		while (Slot < PartyStartPoints.Num() && (!Context.Points.Contains(PartyStartPoints[Slot]) || UsedPoints.Contains(PartyStartPoints[Slot]))) { ++Slot; }
		if (Slot == PartyStartPoints.Num()) { break; }
		Assign(Actor, PartyStartPoints[Slot++]);
	}
	return Context;
}
