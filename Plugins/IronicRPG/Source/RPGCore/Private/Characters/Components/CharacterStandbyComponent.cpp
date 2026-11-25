// Copyright Ironic Studio. All Rights Reserved.
#include "Characters/Components/CharacterStandbyComponent.h"

#include "AbilitySystemComponent.h"
#include "Characters/BaseCharacter.h"
#include "Characters/CombatSignalSubsystem.h"
#include "Characters/Components/CharacterAbilitySystemComponent.h"
#include "Characters/Components/CombatComponent.h"
#include "Characters/Components/RPGCharacterMovementComponent.h"
#include "Engine/World.h"
#include "GameFramework/Controller.h"
#include "NativeGameplayTags.h"
#include "TimerManager.h"
#include "UObject/UObjectGlobals.h"

namespace StandbyFacts
{
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Root, "Standby.Fact");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Ready, "Standby.Fact.Ready");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(MovementInput, "Standby.Fact.HasMovementInput");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Grounded, "Standby.Fact.Grounded");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Airborne, "Standby.Fact.Airborne");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(InCombat, "Standby.Fact.InCombat");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(PartyInCombat, "Standby.Fact.PartyInCombat");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(PlayerControlled, "Standby.Fact.PlayerControlled");
	UE_DEFINE_GAMEPLAY_TAG_STATIC(Suppressed, "Standby.Fact.Suppressed");
}

UCharacterStandbyComponent::UCharacterStandbyComponent(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
	PrimaryComponentTick.bCanEverTick = false;
	FGameplayTagContainer Requirements;
	Requirements.AddTag(StandbyFacts::Ready);
	Requirements.AddTag(StandbyFacts::Grounded);
	RequiredTags = FGameplayTagQuery::MakeQuery_MatchAllTags(Requirements);
	FGameplayTagContainer Blockers;
	Blockers.AddTag(StandbyFacts::MovementInput);
	Blockers.AddTag(StandbyFacts::InCombat);
	Blockers.AddTag(StandbyFacts::Suppressed);
	for (const TCHAR* Name : { TEXT("Character.State.Dying"), TEXT("Character.State.Dead"), TEXT("Character.State.Reviving"),
		TEXT("Character.State.HitReact"), TEXT("Character.State.ActivatingSkill") })
	{
		const FGameplayTag Tag = FGameplayTag::RequestGameplayTag(Name, false);
		if (Tag.IsValid()) { Blockers.AddTag(Tag); }
	}
	BlockedTags = FGameplayTagQuery::MakeQuery_MatchAnyTags(Blockers);
}

void UCharacterStandbyComponent::BeginPlay()
{
	Super::BeginPlay();
	OwnerCharacter = Cast<ABaseCharacter>(GetOwner());
	if (ABaseCharacter* Character = OwnerCharacter.Get())
	{
		Character->MovementModeChangedDelegate.AddUniqueDynamic(this, &ThisClass::HandleMovementModeChanged);
		Character->ReceiveControllerChangedDelegate.AddUniqueDynamic(this, &ThisClass::HandleControllerChanged);
		InitializingHandle = Character->OnCharacterDataInitializing.AddUObject(this, &ThisClass::HandleCharacterInitializing);
		InitializedHandle = Character->OnCharacterDataInitialized.AddUObject(this, &ThisClass::HandleCharacterInitialized);
	}
	CharacterEndingHandle = ABaseCharacter::OnCharacterEndingPlay.AddUObject(this, &ThisClass::HandleCharacterEnding);
	GarbageCollectedHandle = FCoreUObjectDelegates::GetPostGarbageCollect().AddUObject(this, &ThisClass::PruneSuppressions);
	bEnabled = bStartStandbyWhenBeginPlay;
	ReevaluateStandby();
}

void UCharacterStandbyComponent::EndPlay(EEndPlayReason::Type Reason)
{
	bEnding = true;
	EndStandby();
	UnbindSources();
	for (const auto& Pair : Suppressions)
	{
		if (AActor* Actor = Cast<AActor>(Pair.Value.Source.Get()))
		{
			Actor->OnEndPlay.RemoveDynamic(this, &ThisClass::HandleSuppressorEndPlay);
			Actor->OnDestroyed.RemoveDynamic(this, &ThisClass::HandleSuppressorDestroyed);
		}
	}
	Suppressions.Reset();
	Super::EndPlay(Reason);
}

void UCharacterStandbyComponent::Activate(bool bReset)
{
	Super::Activate(bReset);
	if (HasBegunPlay() && !bEnding) { StartStandby(); }
}

void UCharacterStandbyComponent::Deactivate()
{
	EndStandby();
	Super::Deactivate();
}

void UCharacterStandbyComponent::StartStandby()
{
	if (bEnding) { return; }
	bEnabled = true;
	if (HasBegunPlay()) { ReevaluateStandby(); }
}

void UCharacterStandbyComponent::EndStandby()
{
	bEnabled = false;
	bEligible = false;
	if (GetWorld()) { GetWorld()->GetTimerManager().ClearTimer(StandbyTimer); }
	CancelOwnPlayback();
	State = ECharacterStandbyState::Disabled;
}

void UCharacterStandbyComponent::NotifyActivity()
{
	if (GetWorld()) { GetWorld()->GetTimerManager().ClearTimer(StandbyTimer); }
	CancelOwnPlayback();
	State = bEnabled ? ECharacterStandbyState::Blocked : ECharacterStandbyState::Disabled;
	ReevaluateStandby();
}

void UCharacterStandbyComponent::SetStandbyTagQueries(const FGameplayTagQuery& Required, const FGameplayTagQuery& Blocked)
{
	RequiredTags = Required;
	BlockedTags = Blocked;
	ReevaluateStandby();
}

void UCharacterStandbyComponent::RefreshSources()
{
	ABaseCharacter* Character = OwnerCharacter.Get();
	if (!Character) { return; }
	auto* Movement = Cast<URPGCharacterMovementComponent>(Character->GetCharacterMovement());
	if (Movement != BoundMovement.Get())
	{
		if (auto* Old = BoundMovement.Get())
		{
			Old->OnMovementInputStarted.RemoveDynamic(this, &ThisClass::HandleMovementInputChanged);
			Old->OnMovementInputStopped.RemoveDynamic(this, &ThisClass::HandleMovementInputChanged);
		}
		BoundMovement = Movement;
		if (Movement)
		{
			Movement->OnMovementInputStarted.AddUniqueDynamic(this, &ThisClass::HandleMovementInputChanged);
			Movement->OnMovementInputStopped.AddUniqueDynamic(this, &ThisClass::HandleMovementInputChanged);
		}
	}
	UCombatComponent* Combat = Character->FindComponentByClass<UCombatComponent>();
	if (Combat != BoundCombat.Get())
	{
		if (auto* Old = BoundCombat.Get()) { Old->OnCombatStateChanged.Remove(CombatHandle); }
		BoundCombat = Combat;
		CombatHandle.Reset();
		if (Combat) { CombatHandle = Combat->OnCombatStateChanged.AddUObject(this, &ThisClass::HandleCombatChanged); }
	}
	UAbilitySystemComponent* ASC = Character->AbilitySystemComponent;
	if (ASC != BoundASC.Get())
	{
		if (auto* Old = BoundASC.Get()) { Old->RegisterGenericGameplayTagEvent().Remove(TagsHandle); }
		BoundASC = ASC;
		TagsHandle.Reset();
		if (ASC) { TagsHandle = ASC->RegisterGenericGameplayTagEvent().AddUObject(this, &ThisClass::HandleTagsChanged); }
	}
	UCombatSignalSubsystem* Signals = GetWorld()->GetSubsystem<UCombatSignalSubsystem>();
	if (Signals != BoundSignals.Get())
	{
		if (auto* Old = BoundSignals.Get()) { Old->OnCombatContextChanged.Remove(ContextHandle); }
		BoundSignals = Signals;
		ContextHandle.Reset();
		if (Signals) { ContextHandle = Signals->OnCombatContextChanged.AddUObject(this, &ThisClass::ReevaluateStandby); }
	}
}

void UCharacterStandbyComponent::UnbindSources()
{
	if (auto* Movement = BoundMovement.Get())
	{
		Movement->OnMovementInputStarted.RemoveDynamic(this, &ThisClass::HandleMovementInputChanged);
		Movement->OnMovementInputStopped.RemoveDynamic(this, &ThisClass::HandleMovementInputChanged);
	}
	if (auto* Combat = BoundCombat.Get()) { Combat->OnCombatStateChanged.Remove(CombatHandle); }
	if (auto* ASC = BoundASC.Get()) { ASC->RegisterGenericGameplayTagEvent().Remove(TagsHandle); }
	if (auto* Signals = BoundSignals.Get()) { Signals->OnCombatContextChanged.Remove(ContextHandle); }
	if (auto* Character = OwnerCharacter.Get())
	{
		Character->MovementModeChangedDelegate.RemoveDynamic(this, &ThisClass::HandleMovementModeChanged);
		Character->ReceiveControllerChangedDelegate.RemoveDynamic(this, &ThisClass::HandleControllerChanged);
		Character->OnCharacterDataInitializing.Remove(InitializingHandle);
		Character->OnCharacterDataInitialized.Remove(InitializedHandle);
	}
	ABaseCharacter::OnCharacterEndingPlay.Remove(CharacterEndingHandle);
	FCoreUObjectDelegates::GetPostGarbageCollect().Remove(GarbageCollectedHandle);
	BoundMovement.Reset();
	BoundCombat.Reset();
	BoundASC.Reset();
	BoundSignals.Reset();
}

FGameplayTagContainer UCharacterStandbyComponent::BuildContext() const
{
	FGameplayTagContainer Tags;
	ABaseCharacter* Character = OwnerCharacter.Get();
	if (!Character || Character->IsActorBeingDestroyed() || Character->HasCharacterEndedPlay()) { return Tags; }
	UAbilitySystemComponent* ASC = BoundASC.Get();
	if (ASC)
	{
		FGameplayTagContainer Owned;
		ASC->GetOwnedGameplayTags(Owned);
		// The reserved fact namespace is produced only by this snapshot, never trusted from ASC state.
		for (const FGameplayTag& Tag : Owned) { if (!Tag.MatchesTag(StandbyFacts::Root)) { Tags.AddTag(Tag); } }
	}
	URPGCharacterMovementComponent* Movement = BoundMovement.Get();
	const UCombatSignalSubsystem* Signals = BoundSignals.Get();
	const FCombatParticipationInfo Participation = Signals ? Signals->QueryCombatParticipation(Character) : FCombatParticipationInfo();
	const bool bReady = !bCharacterChanging && Character->IsCharacterDataInitialized() && Movement && Movement->IsRegistered()
		&& ASC && ASC->IsRegistered() && Participation.bReady;
	if (bReady) { Tags.AddTag(StandbyFacts::Ready); }
	if (Movement)
	{
		if (Movement->HasMovementInput()) { Tags.AddTag(StandbyFacts::MovementInput); }
		if (Movement->IsMovingOnGround()) { Tags.AddTag(StandbyFacts::Grounded); }
		if (Movement->IsFalling()) { Tags.AddTag(StandbyFacts::Airborne); }
	}
	const UCombatComponent* Combat = BoundCombat.Get();
	if (Participation.bInCombatGroup || (Combat && Combat->IsRegistered() && Combat->IsInCombat())) { Tags.AddTag(StandbyFacts::InCombat); }
	if (Participation.bPartyInCombat) { Tags.AddTag(StandbyFacts::PartyInCombat); }
	const AController* Controller = Character->GetController();
	if (Controller && Controller->IsPlayerController()) { Tags.AddTag(StandbyFacts::PlayerControlled); }
	for (const auto& Pair : Suppressions)
	{
		if (!Pair.Value.Source.IsValid()) { continue; }
		Tags.AddTag(StandbyFacts::Suppressed);
		if (Pair.Value.Reason.IsValid() && !Pair.Value.Reason.MatchesTag(StandbyFacts::Root)) { Tags.AddTag(Pair.Value.Reason); }
	}
	return Tags;
}

bool UCharacterStandbyComponent::MatchesEligibility() const
{
	return bEnabled && !bEnding && OwnerCharacter.IsValid() && !OwnerCharacter->HasCharacterEndedPlay()
		&& StandbyAnimTag.IsValid() && FMath::IsFinite(MinStandbyInterval) && FMath::IsFinite(MaxStandbyInterval)
		&& MinStandbyInterval > 0.f && MaxStandbyInterval >= MinStandbyInterval
		&& FMath::IsFinite(StandbyBlendOutTime) && StandbyBlendOutTime >= 0.f
		&& (RequiredTags.IsEmpty() || RequiredTags.Matches(ContextTags))
		&& (BlockedTags.IsEmpty() || !BlockedTags.Matches(ContextTags));
}

void UCharacterStandbyComponent::ReevaluateStandby()
{
	if (!HasBegunPlay() || bEnding || !GetWorld()) { return; }
	if (bReevaluating) { bReevaluateAgain = true; return; }
	TGuardValue<bool> Guard(bReevaluating, true);
	do
	{
		bReevaluateAgain = false;
		RefreshSources();
		ContextTags = BuildContext();
		bEligible = MatchesEligibility();
		if (!bEligible)
		{
			GetWorld()->GetTimerManager().ClearTimer(StandbyTimer);
			CancelOwnPlayback();
			State = bEnabled ? ECharacterStandbyState::Blocked : ECharacterStandbyState::Disabled;
		}
		else if (State == ECharacterStandbyState::Blocked || State == ECharacterStandbyState::Disabled
			|| (State == ECharacterStandbyState::Waiting && !GetWorld()->GetTimerManager().TimerExists(StandbyTimer)))
		{
			ScheduleStandby();
		}
	} while (bReevaluateAgain && !bEnding);
}

void UCharacterStandbyComponent::ScheduleStandby()
{
	if (!bEligible || !bEnabled || bEnding) { return; }
	const uint32 TimerGeneration = Generation;
	State = ECharacterStandbyState::Waiting;
	GetWorld()->GetTimerManager().SetTimer(StandbyTimer, FTimerDelegate::CreateWeakLambda(this, [this, TimerGeneration]()
	{
		if (TimerGeneration == Generation) { TriggerStandbyAction(); }
	}), FMath::FRandRange(MinStandbyInterval, MaxStandbyInterval), false);
}

void UCharacterStandbyComponent::TriggerStandbyAction()
{
	GetWorld()->GetTimerManager().ClearTimer(StandbyTimer);
	RefreshSources();
	ContextTags = BuildContext();
	bEligible = MatchesEligibility();
	if (!bEligible) { ReevaluateStandby(); return; }
	const uint32 RequestGeneration = ++Generation;
	State = ECharacterStandbyState::Loading;
	ABaseCharacter* Character = OwnerCharacter.Get();
	const auto Request = Character->RequestAnimMontageByTag(StandbyAnimTag);
	if (RequestGeneration != Generation || !bEnabled || bEnding)
	{
		Character->CancelAnimMontageRequest(Request, StandbyBlendOutTime);
		return;
	}
	ActiveRequest = Request;
	if (!Request)
	{
		State = ECharacterStandbyState::Blocked;
		ReevaluateStandby();
		return;
	}
	RequestSettledHandle = Request->OnSettled.AddWeakLambda(this, [this, RequestGeneration]() { HandleRequestSettled(RequestGeneration); });
	PlaybackEndedHandle = Request->OnPlaybackEnded.AddWeakLambda(this, [this, RequestGeneration]() { HandlePlaybackEnded(RequestGeneration); });
	if (Request->bFinished) { HandleRequestSettled(RequestGeneration); }
}

void UCharacterStandbyComponent::CancelOwnPlayback()
{
	++Generation;
	const auto Request = MoveTemp(ActiveRequest);
	if (!Request) { return; }
	Request->OnSettled.Remove(RequestSettledHandle);
	Request->OnPlaybackEnded.Remove(PlaybackEndedHandle);
	RequestSettledHandle.Reset();
	PlaybackEndedHandle.Reset();
	if (ABaseCharacter* Character = OwnerCharacter.Get()) { Character->CancelAnimMontageRequest(Request, StandbyBlendOutTime); }
}

void UCharacterStandbyComponent::HandleRequestSettled(uint32 RequestGeneration)
{
	if (RequestGeneration != Generation || !ActiveRequest || bEnding) { return; }
	if (ActiveRequest->bSucceeded && !ActiveRequest->bCanceled && !ActiveRequest->bPlaybackEnded)
	{
		State = ECharacterStandbyState::Playing;
		ReevaluateStandby();
	}
	else
	{
		CancelOwnPlayback();
		State = ECharacterStandbyState::Blocked;
		ReevaluateStandby();
	}
}

void UCharacterStandbyComponent::HandlePlaybackEnded(uint32 RequestGeneration)
{
	if (RequestGeneration != Generation || !ActiveRequest || bEnding) { return; }
	CancelOwnPlayback();
	State = ECharacterStandbyState::Blocked;
	ReevaluateStandby();
}

float UCharacterStandbyComponent::GetRemainingStandbyTime() const
{
	return GetWorld() ? FMath::Max(0.f, GetWorld()->GetTimerManager().GetTimerRemaining(StandbyTimer)) : 0.f;
}

FGuid UCharacterStandbyComponent::AcquireStandbySuppression(UObject* Source, FGameplayTag Reason)
{
	if (!IsValid(Source) || bEnding || (Source->GetWorld() && Source->GetWorld() != GetWorld())) { return FGuid(); }
	const FGuid Handle = FGuid::NewGuid();
	Suppressions.Add(Handle, { Source, Reason });
	if (AActor* Actor = Cast<AActor>(Source))
	{
		Actor->OnEndPlay.AddUniqueDynamic(this, &ThisClass::HandleSuppressorEndPlay);
		Actor->OnDestroyed.AddUniqueDynamic(this, &ThisClass::HandleSuppressorDestroyed);
	}
	ReevaluateStandby();
	return Handle;
}

bool UCharacterStandbyComponent::ReleaseStandbySuppression(const UObject* Source, FGuid Handle)
{
	const FSuppression* Suppression = Suppressions.Find(Handle);
	if (!Suppression || Suppression->Source.Get() != Source) { return false; }
	Suppressions.Remove(Handle);
	if (AActor* Actor = Cast<AActor>(const_cast<UObject*>(Source)))
	{
		bool bStillOwned = false;
		for (const auto& Pair : Suppressions) { bStillOwned |= Pair.Value.Source.Get() == Source; }
		if (!bStillOwned)
		{
			Actor->OnEndPlay.RemoveDynamic(this, &ThisClass::HandleSuppressorEndPlay);
			Actor->OnDestroyed.RemoveDynamic(this, &ThisClass::HandleSuppressorDestroyed);
		}
	}
	ReevaluateStandby();
	return true;
}

void UCharacterStandbyComponent::PruneSuppressions()
{
	bool bRemoved = false;
	for (auto It = Suppressions.CreateIterator(); It; ++It)
	{
		if (!It.Value().Source.IsValid()) { It.RemoveCurrent(); bRemoved = true; }
	}
	if (bRemoved) { ReevaluateStandby(); }
}

void UCharacterStandbyComponent::HandleSuppressorEndPlay(AActor* Actor, EEndPlayReason::Type Reason)
{
	for (auto It = Suppressions.CreateIterator(); It; ++It)
	{
		if (!It.Value().Source.IsValid() || It.Value().Source.Get() == Actor) { It.RemoveCurrent(); }
	}
	Actor->OnEndPlay.RemoveDynamic(this, &ThisClass::HandleSuppressorEndPlay);
	Actor->OnDestroyed.RemoveDynamic(this, &ThisClass::HandleSuppressorDestroyed);
	ReevaluateStandby();
}

void UCharacterStandbyComponent::HandleSuppressorDestroyed(AActor* Actor) { HandleSuppressorEndPlay(Actor, EEndPlayReason::Destroyed); }
void UCharacterStandbyComponent::HandleMovementInputChanged() { ReevaluateStandby(); }
void UCharacterStandbyComponent::HandleMovementModeChanged(ACharacter*, EMovementMode, uint8) { ReevaluateStandby(); }
void UCharacterStandbyComponent::HandleControllerChanged(APawn*, AController*, AController*) { ReevaluateStandby(); }
void UCharacterStandbyComponent::HandleTagsChanged(FGameplayTag, int32) { ReevaluateStandby(); }
void UCharacterStandbyComponent::HandleCombatChanged(bool) { ReevaluateStandby(); }
void UCharacterStandbyComponent::HandleCharacterInitializing(ABaseCharacter*) { bCharacterChanging = true; ReevaluateStandby(); }
void UCharacterStandbyComponent::HandleCharacterInitialized(ABaseCharacter*) { bCharacterChanging = false; ReevaluateStandby(); }
void UCharacterStandbyComponent::HandleCharacterEnding(ABaseCharacter* Character)
{
	if (Character == OwnerCharacter.Get()) { bEnding = true; EndStandby(); }
}
