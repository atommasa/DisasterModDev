// Copyright Ironic Studio. All Rights Reserved.
#include "Controllers/RPGAIController.h"
#include "AI/CombatTerritoryComponent.h"
#include "Characters/CombatActorValidation.h"

#include "AISystem.h"

#include "AbilitySystemComponent.h"
#include "Abilities/RPGAbilitySystemComponent.h"
#include "Characters/BaseCharacter.h"
#include "Characters/Components/CombatComponent.h"
#include "Characters/Components/RPGCharacterMovementComponent.h"
#include "Components/StateTreeAIComponent.h"
#include "Components/StateTreeAIComponentSchema.h"
#include "NativeGameplayTags.h"
#include "Perception/AIPerceptionComponent.h"
#include "Perception/AISenseConfig_Damage.h"
#include "Perception/AISenseConfig_Hearing.h"
#include "Perception/AISense_Damage.h"
#include "Perception/AISenseConfig_Sight.h"
#include "Perception/AISense_Sight.h"
#include "TimerManager.h"
#include "StateTree.h"
#include "Engine/AssetManager.h"
#include "Engine/StreamableManager.h"
#include "Algo/AllOf.h"
#include "NavigationPath.h"
#include "Navigation/PathFollowingComponent.h"

FPathFollowingRequestResult ARPGAIController::MoveTo(const FAIMoveRequest& MoveRequest, FNavPathSharedPtr* OutPath)
{
	const AActor* GoalActor = MoveRequest.GetGoalActor();
	const FVector Goal = MoveRequest.IsMoveToActorRequest() && IsValid(GoalActor) ? GoalActor->GetActorLocation() : MoveRequest.GetGoalLocation();
	if (!UCombatTerritoryComponent::CanMoveTo(GetPawn(), Goal))
	{
		if (OutPath) { OutPath->Reset(); }
		return FPathFollowingRequestResult();
	}
	return Super::MoveTo(MoveRequest, OutPath);
}

FAIRequestID ARPGAIController::RequestMove(const FAIMoveRequest& MoveRequest, FNavPathSharedPtr Path)
{
	if (const UCombatTerritoryComponent* Territory = UCombatTerritoryComponent::Find(GetPawn()))
	{
		if (!Path.IsValid() || !Territory->AllowsPath(*Path)) { return FAIRequestID::InvalidRequest; }
	}
	return Super::RequestMove(MoveRequest, Path);
}

UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_StateTreeTagsChanged, "AI.StateTree.TagsChanged");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_StateTreePerceptionChanged, "AI.StateTree.PerceptionChanged");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_StateTreeCombatChanged, "AI.StateTree.CombatChanged");
UE_DEFINE_GAMEPLAY_TAG_STATIC(TAG_StateTreeStoryModeChanged, "AI.StateTree.StoryModeChanged");

struct FPerceivedActorStateSubscriptions
{
	struct FSubscription
	{
	public:
		TWeakObjectPtr<UAbilitySystemComponent> ASC;
		TWeakObjectPtr<UCombatComponent> Combat;
		TWeakObjectPtr<ARPGAIController> TargetController;
		FDelegateHandle Tags;
		FDelegateHandle Availability;
		FDelegateHandle CombatState;
		FDelegateHandle Engagement;
	public:
		void Unbind()
		{
			if (UAbilitySystemComponent* Component = ASC.Get()) { Component->RegisterGenericGameplayTagEvent().Remove(Tags); }
			if (UCombatComponent* Component = Combat.Get())
			{
				Component->OnCombatAvailabilityChanged.Remove(Availability);
				Component->OnCombatStateChanged.Remove(CombatState);
			}
			if (ARPGAIController* Controller = TargetController.Get()) { Controller->OnEngagementTargetChanged.Remove(Engagement); }
		}
	};
public:
	TMap<TWeakObjectPtr<AActor>, FSubscription> Subscriptions;
public:
	~FPerceivedActorStateSubscriptions()
	{
		for (auto& Pair : Subscriptions) { Pair.Value.Unbind(); }
	}
	void Sync(ARPGAIController& Controller, const TArray<AActor*>& Actors)
	{
		for (auto It = Subscriptions.CreateIterator(); It; ++It)
		{
			if (!It.Key().IsValid() || !Actors.Contains(It.Key().Get())) { It.Value().Unbind(); It.RemoveCurrent(); }
		}
		for (AActor* Actor : Actors)
		{
			if (!Subscriptions.Contains(Actor))
			{
				FSubscription State;
				State.ASC = Actor->FindComponentByClass<UAbilitySystemComponent>();
				State.Combat = Actor->FindComponentByClass<UCombatComponent>();
				if (UAbilitySystemComponent* ASC = State.ASC.Get())
				{
					State.Tags = ASC->RegisterGenericGameplayTagEvent().AddWeakLambda(&Controller,
						[&Controller](FGameplayTag, int32) { Controller.HandlePerceivedActorStateChanged(); });
				}
				if (UCombatComponent* Combat = State.Combat.Get())
				{
					State.Availability = Combat->OnCombatAvailabilityChanged.AddUObject(&Controller, &ARPGAIController::HandlePerceivedActorStateChanged);
					State.CombatState = Combat->OnCombatStateChanged.AddWeakLambda(&Controller,
						[&Controller](bool) { Controller.HandlePerceivedActorStateChanged(); });
				}
				Subscriptions.Add(Actor, State);
			}
			FSubscription& State = Subscriptions.FindChecked(Actor);
			const APawn* Pawn = Cast<APawn>(Actor);
			ARPGAIController* CurrentController = Pawn ? Cast<ARPGAIController>(Pawn->GetController()) : nullptr;
			if (State.TargetController.Get() != CurrentController)
			{
				if (ARPGAIController* Previous = State.TargetController.Get()) { Previous->OnEngagementTargetChanged.Remove(State.Engagement); }
				State.TargetController = CurrentController;
				State.Engagement.Reset();
				if (CurrentController)
				{
					State.Engagement = CurrentController->OnEngagementTargetChanged.AddUObject(&Controller, &ARPGAIController::HandlePerceivedActorStateChanged);
				}
			}
		}
	}
};

ARPGAIController::ARPGAIController(const FObjectInitializer& ObjectInitializer) : Super(ObjectInitializer)
{
	StateTreeComponent = CreateDefaultSubobject<UStateTreeAIComponent>(TEXT("StateTreeComp"));
	StateTreeComponent->SetStartLogicAutomatically(false);
	BrainComponent = StateTreeComponent;
	bStartAILogicOnPossess = false;
	bStopAILogicOnUnposses = true;

	ConfigurePerceptionSystem();
}

void ARPGAIController::ConfigurePerceptionSystem()
{
	SetPerceptionComponent(*CreateDefaultSubobject<UAIPerceptionComponent>(TEXT("PerceptionComp")));
	SightConfig = CreateDefaultSubobject<UAISenseConfig_Sight>(TEXT("SightConfig"));
	SightConfig->SightRadius = 1500.0f;
	SightConfig->LoseSightRadius = 1800.0f;
	// Auto-success skips LOS and reuses an old sight point, which makes search destinations stale.
	SightConfig->AutoSuccessRangeFromLastSeenLocation = FAISystem::InvalidRange;
	SightConfig->PeripheralVisionAngleDegrees = 120.0f;
	SightConfig->SetMaxAge(5.0f);
	SightConfig->DetectionByAffiliation.bDetectEnemies = true;
	SightConfig->DetectionByAffiliation.bDetectNeutrals = true;
	SightConfig->DetectionByAffiliation.bDetectFriendlies = true;
	GetPerceptionComponent()->ConfigureSense(*SightConfig);
	GetPerceptionComponent()->SetDominantSense(SightConfig->GetSenseImplementation());
	HearingConfig = CreateDefaultSubobject<UAISenseConfig_Hearing>(TEXT("HearingConfig"));
	HearingConfig->HearingRange = 1000.0f;
	HearingConfig->SetMaxAge(5.0f);
	HearingConfig->DetectionByAffiliation = SightConfig->DetectionByAffiliation;
	GetPerceptionComponent()->ConfigureSense(*HearingConfig);
	DamageConfig = CreateDefaultSubobject<UAISenseConfig_Damage>(TEXT("DamageConfig"));
	DamageConfig->SetMaxAge(5.0f);
	GetPerceptionComponent()->ConfigureSense(*DamageConfig);
}

void ARPGAIController::BeginPlay()
{
	Super::BeginPlay();
	StartCharacterStateTree();
}

void ARPGAIController::OnPossess(APawn* InPawn)
{
	StopCharacterStateTree();
	Super::OnPossess(InPawn);
	GetPerceptionComponent()->OnTargetPerceptionUpdated.AddUniqueDynamic(this, &ThisClass::OnTargetDetected);
	if (ABaseCharacter* ControlledCharacter = Cast<ABaseCharacter>(InPawn))
	{
		BoundCharacter = ControlledCharacter;
		BoundCombatComponent = ControlledCharacter->CombatComponent;
		if (UCombatComponent* Combat = BoundCombatComponent.Get())
		{
			CombatStateHandle = Combat->OnCombatStateChanged.AddUObject(this, &ThisClass::HandleCombatStateChanged);
		}
		InitializedHandle = ControlledCharacter->OnCharacterDataInitialized.AddUObject(this, &ThisClass::HandleCharacterInitialized);
		InitializingHandle = ControlledCharacter->OnCharacterDataInitializing.AddUObject(this, &ThisClass::HandleCharacterInitializing);
		StartCharacterStateTree();
	}
}

void ARPGAIController::HandleCharacterInitialized(ABaseCharacter* ControlledCharacter)
{
	if (ControlledCharacter == GetPawn())
	{
		StartCharacterStateTree();
	}
}

void ARPGAIController::HandleCharacterInitializing(ABaseCharacter* ControlledCharacter)
{
	if (ControlledCharacter == GetPawn())
	{
		CancelStateTreeLoad();
		StateTreeComponent->StopLogic(TEXT("Character data is changing"));
		StateTreeComponent->SetLinkedStateTreeOverrides(FStateTreeReferenceOverrides());
		StateTreeComponent->SetStateTree(nullptr);
		StopMovement();
	}
}

bool ARPGAIController::StartCharacterStateTree()
{
	ABaseCharacter* ControlledCharacter = BoundCharacter.Get();
	if (!HasAuthority() || !HasActorBegunPlay() || !ControlledCharacter || ControlledCharacter != GetPawn()
		|| !ControlledCharacter->IsCharacterDataInitialized())
	{
		return false;
	}
	const auto* Movement = Cast<URPGCharacterMovementComponent>(ControlledCharacter->GetCharacterMovement());
	if (Movement && Movement->HasPartySwitchMovement()) { return false; }
	if (StateTreeComponent->GetStateTreeRunStatus() == EStateTreeRunStatus::Running)
	{
		return true;
	}
	if (bStateTreeLoadPending) { return false; }
	const UCharacterAsset* Asset = ControlledCharacter->GetCharacterAsset();
	if (!Asset) { return false; }
	CancelStateTreeLoad();
	PendingStateTreeConfig = Asset->GetStateTreeConfig();
	TArray<FSoftObjectPath> Paths;
	PendingStateTreeConfig.GetAssetPaths(Paths);
	if (PendingStateTreeConfig.Root.StateTree.IsNull()) { return false; }
	const uint32 Generation = StateTreeLoadGeneration;
	const bool bAlreadyLoaded = Algo::AllOf(Paths, [](const FSoftObjectPath& Path) { return Path.ResolveObject() != nullptr; });
	if (bAlreadyLoaded) { return StartLoadedCharacterStateTree(Generation, Asset); }
	bStateTreeLoadPending = true;
	StateTreeLoadHandle = UAssetManager::GetStreamableManager().RequestAsyncLoad(Paths,
		FStreamableDelegate::CreateWeakLambda(this, [this, Generation, WeakAsset = TWeakObjectPtr<const UCharacterAsset>(Asset)]()
		{
			if (Generation != StateTreeLoadGeneration) { return; }
			bStateTreeLoadPending = false;
			StartLoadedCharacterStateTree(Generation, WeakAsset.Get());
		}));
	if (!StateTreeLoadHandle)
	{
		bStateTreeLoadPending = false;
		UE_LOG(LogTemp, Warning, TEXT("StateTree AI %s could not request its asynchronous configuration load."), *GetName());
	}
	return false;
}

void ARPGAIController::CancelStateTreeLoad()
{
	++StateTreeLoadGeneration;
	bStateTreeLoadPending = false;
	if (StateTreeLoadHandle) { StateTreeLoadHandle->CancelHandle(); StateTreeLoadHandle.Reset(); }
	PendingStateTreeConfig = FCharacterStateTreeConfig();
}

bool ARPGAIController::StartLoadedCharacterStateTree(uint32 Generation, const UCharacterAsset* ExpectedAsset)
{
	ABaseCharacter* ControlledCharacter = BoundCharacter.Get();
	if (Generation != StateTreeLoadGeneration || !HasAuthority() || !HasActorBegunPlay()
		|| !ControlledCharacter || ControlledCharacter != GetPawn() || !ControlledCharacter->IsCharacterDataInitialized()
		|| !ExpectedAsset || ExpectedAsset != ControlledCharacter->GetCharacterAsset()) { return false; }
	const auto* Movement = Cast<URPGCharacterMovementComponent>(ControlledCharacter->GetCharacterMovement());
	if (Movement && Movement->HasPartySwitchMovement()) { return false; }
	FStateTreeReference Root;
	FStateTreeReferenceOverrides Overrides;
	FString Error;
	if (!PendingStateTreeConfig.BuildReferences(Root, Overrides, Error))
	{
		UE_LOG(LogTemp, Warning, TEXT("StateTree AI %s rejected character configuration: %s"), *GetName(), *Error);
		return false;
	}
	// UE 5.8 can retain its component running flag after an execution reaches a terminal status.
	StateTreeComponent->StopLogic(TEXT("Starting a fresh execution"));
	StateTreeComponent->SetLinkedStateTreeOverrides(FStateTreeReferenceOverrides());
	StateTreeComponent->SetStateTreeReference(MoveTemp(Root));
	StateTreeComponent->SetLinkedStateTreeOverrides(MoveTemp(Overrides));
	if (!BoundAbilitySystem.IsValid() && ControlledCharacter->AbilitySystemComponent)
	{
		BoundAbilitySystem = ControlledCharacter->AbilitySystemComponent.Get();
		TagsHandle = BoundAbilitySystem->RegisterGenericGameplayTagEvent().AddUObject(this, &ThisClass::HandleTagsChanged);
	}
	RefreshVisibleHostiles();
	StateTreeComponent->StartLogic();
	const bool bRunning = StateTreeComponent->GetStateTreeRunStatus() == EStateTreeRunStatus::Running;
	if (bRunning && IsValid(CurrentEngagementTarget))
	{
		StateTreeComponent->SendStateTreeEvent(TAG_StateTreePerceptionChanged);
	}
	if (bRunning && IsStoryModeRequested())
	{
		StateTreeComponent->SendStateTreeEvent(TAG_StateTreeStoryModeChanged);
	}
	return bRunning;
}

bool ARPGAIController::SetStoryModeRequest(FGuid RequestId, bool bRequested)
{
	if (!RequestId.IsValid()) { return false; }
	const bool bWasRequested = IsStoryModeRequested();
	if (bRequested)
	{
		if (!HasAuthority() || !IsValid(GetPawn()) || bStoppingCharacterControl || IsActorBeingDestroyed()) { return false; }
		StoryModeRequests.Add(RequestId);
	}
	else if (StoryModeRequests.Remove(RequestId) == 0) { return false; }

	if (bWasRequested != IsStoryModeRequested()) { NotifyStoryModeRequestedChanged(); }
	return true;
}

void ARPGAIController::NotifyStoryModeRequestedChanged()
{
	GetWorld()->GetTimerManager().ClearTimer(StoryModePerceptionResume);
	if (StateTreeComponent->GetStateTreeRunStatus() == EStateTreeRunStatus::Running)
	{
		StateTreeComponent->SendStateTreeEvent(TAG_StateTreeStoryModeChanged);
	}
	if (!IsStoryModeRequested() && !bStoppingCharacterControl && HasAuthority() && IsValid(GetPawn()))
	{
		const TWeakObjectPtr<APawn> ExpectedPawn(GetPawn());
		// Let StoryModeChanged select the autonomous branch before waking its perception transitions.
		// A regular pending timer avoids SetTimerForNextTick's possible same-frame execution.
		GetWorld()->GetTimerManager().SetTimer(StoryModePerceptionResume, FTimerDelegate::CreateWeakLambda(this, [this, ExpectedPawn]()
		{
			if (!ExpectedPawn.IsValid() || GetPawn() != ExpectedPawn.Get() || IsStoryModeRequested() || bStoppingCharacterControl || IsActorBeingDestroyed())
			{
				return;
			}
			GetPerceptionComponent()->RequestStimuliListenerUpdate();
			RefreshVisibleHostiles();
			if (IsStoryModeRequested() || GetPawn() != ExpectedPawn.Get() || IsActorBeingDestroyed()) { return; }
			if (StateTreeComponent->GetStateTreeRunStatus() == EStateTreeRunStatus::Running)
			{
				// Continuous sight does not emit a new edge when the story ends.
				StateTreeComponent->SendStateTreeEvent(TAG_StateTreePerceptionChanged);
			}
		}), UE_SMALL_NUMBER, false);
	}
	OnStoryModeRequestedChanged.Broadcast(IsStoryModeRequested());
}

void ARPGAIController::StopCharacterStateTree()
{
	TGuardValue<bool> StopGuard(bStoppingCharacterControl, true);
	GetWorld()->GetTimerManager().ClearTimer(StoryModePerceptionResume);
	CancelStateTreeLoad();
	StateTreeComponent->StopLogic(TEXT("Character control ended"));
	GetPerceptionComponent()->OnTargetPerceptionUpdated.RemoveDynamic(this, &ThisClass::OnTargetDetected);
	PerceivedActorStates.Reset();
	StopMovement();
	if (ABaseCharacter* ControlledCharacter = BoundCharacter.Get())
	{
		ControlledCharacter->OnCharacterDataInitialized.Remove(InitializedHandle);
		ControlledCharacter->OnCharacterDataInitializing.Remove(InitializingHandle);
	}
	if (UCombatComponent* Combat = BoundCombatComponent.Get())
	{
		Combat->OnCombatStateChanged.Remove(CombatStateHandle);
	}
	if (UAbilitySystemComponent* ASC = BoundAbilitySystem.Get())
	{
		ASC->RegisterGenericGameplayTagEvent().Remove(TagsHandle);
	}
	InitializedHandle.Reset();
	InitializingHandle.Reset();
	TagsHandle.Reset();
	CombatStateHandle.Reset();
	BoundCharacter.Reset();
	BoundAbilitySystem.Reset();
	BoundCombatComponent.Reset();
	VisibleHostileActors.Reset();
	SetEngagementTarget(nullptr);
	ClearLastSeenLocation();
	StateTreeComponent->SetLinkedStateTreeOverrides(FStateTreeReferenceOverrides());
	StateTreeComponent->SetStateTree(nullptr);
	if (IsStoryModeRequested())
	{
		StoryModeRequests.Reset();
		NotifyStoryModeRequestedChanged();
	}
}

void ARPGAIController::OnUnPossess()
{
	StopCharacterStateTree();
	Super::OnUnPossess();
}

void ARPGAIController::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	StopCharacterStateTree();
	Super::EndPlay(EndPlayReason);
}

void ARPGAIController::HandleTagsChanged(const FGameplayTag Tag, int32 NewCount)
{
	if (GetPawn() && StateTreeComponent->GetStateTreeRunStatus() == EStateTreeRunStatus::Running)
	{
		StateTreeComponent->SendStateTreeEvent(TAG_StateTreeTagsChanged);
	}
}

void ARPGAIController::HandleCombatStateChanged(bool bInCombat)
{
	RefreshEngagementTarget();
	if (bInCombat && GetPawn() && CurrentEngagementTarget)
	{
		if (UCombatSignalSubsystem* Signals = GetWorld()->GetSubsystem<UCombatSignalSubsystem>())
		{
			Signals->ReportAICombatTarget(GetPawn(), CurrentEngagementTarget);
		}
	}
	if (!bInCombat)
	{
		ClearLastSeenLocation();
	}
	if (GetPawn() && StateTreeComponent->GetStateTreeRunStatus() == EStateTreeRunStatus::Running)
	{
		StateTreeComponent->SendStateTreeEvent(TAG_StateTreeCombatChanged);
	}
}

bool ARPGAIController::TryGetFreshLastSeenLocation(FVector& OutLocation) const
{
	OutLocation = FVector::ZeroVector;
	const UWorld* World = GetWorld();
	const ABaseCharacter* Observer = Cast<ABaseCharacter>(GetPawn());
	const ABaseCharacter* Source = Cast<ABaseCharacter>(LastSeenSource.Get());
	if (!World || !IsValid(Observer) || !UE::IronicRPG::Combat::IsActorAvailable(Source) || CurrentEngagementTarget
		|| LastSeenTimeSeconds < 0.0 || LastSeenLocation.ContainsNaN()
		|| LastSeenLocationMaxAge <= 0.0f || World->GetTimeSeconds() - LastSeenTimeSeconds < 0.0
		|| World->GetTimeSeconds() - LastSeenTimeSeconds > LastSeenLocationMaxAge
		|| Observer->GetTeamAttitudeTowards(static_cast<const AActor*>(Source)) != ETeamAttitude::Hostile
		|| (Source->CombatComponent && Source->CombatComponent->IsCharacterDead()))
	{
		return false;
	}
	OutLocation = LastSeenLocation;
	return true;
}

void ARPGAIController::ClearLastSeenLocation()
{
	LastSeenSource.Reset();
	LastSeenLocation = FVector::ZeroVector;
	LastSeenTimeSeconds = -1.0;
}

void ARPGAIController::CaptureLostSightLocation(AActor* Actor)
{
	if (!UE::IronicRPG::Combat::IsActorAvailable(Actor)) { return; }
	const FActorPerceptionInfo* Info = GetPerceptionComponent()->GetActorInfo(*Actor);
	const int32 SightID = UAISense::GetSenseID(UAISense_Sight::StaticClass());
	if (!Info || !Info->LastSensedStimuli.IsValidIndex(SightID))
	{
		return;
	}
	// Perception preserves the last successful location when it marks Sight as no longer sensed.
	const FAIStimulus& Sight = Info->LastSensedStimuli[SightID];
	if (!Sight.IsValid() || Sight.IsExpired() || Sight.WasSuccessfullySensed()
		|| Sight.StimulusLocation == FAISystem::InvalidLocation || Sight.StimulusLocation.ContainsNaN())
	{
		return;
	}
	if (const UWorld* World = GetWorld())
	{
		LastSeenSource = Actor;
		LastSeenLocation = Sight.StimulusLocation;
		LastSeenTimeSeconds = World->GetTimeSeconds();
	}
}

void ARPGAIController::SetEngagementTarget(AActor* Target)
{
	AActor* Previous = CurrentEngagementTarget.Get();
	if (Previous == Target)
	{
		return;
	}
	if (Previous)
	{
		Previous->OnEndPlay.RemoveDynamic(this, &ThisClass::OnEngagementTargetEndPlay);
	}
	if (!Target && IsValid(Previous))
	{
		CaptureLostSightLocation(Previous);
	}
	CurrentEngagementTarget = Target;
	if (!bStoppingCharacterControl)
	{
		if (UCombatTerritoryComponent* Territory = UCombatTerritoryComponent::Find(GetPawn()))
		{
			Territory->HandleEngagementChanged(Previous, Target);
		}
	}
	if (Target)
	{
		ClearLastSeenLocation();
		Target->OnEndPlay.AddUniqueDynamic(this, &ThisClass::OnEngagementTargetEndPlay);
	}
	OnEngagementTargetChanged.Broadcast();
	if (!bStoppingCharacterControl && GetPawn())
	{
		if (UCombatSignalSubsystem* Signals = GetWorld()->GetSubsystem<UCombatSignalSubsystem>())
		{
			Signals->ReportAICombatTarget(GetPawn(), Target);
		}
	}
}

void ARPGAIController::RefreshVisibleHostiles(AActor* UpdatedActor, const AActor* ExcludedActor)
{
	if (bEvaluatingEngagementSelection) { return; }
	TGuardValue<bool> SelectionGuard(bEvaluatingEngagementSelection, true);
	const ABaseCharacter* Observer = Cast<ABaseCharacter>(GetPawn());
	if (!Observer)
	{
		VisibleHostileActors.Reset();
		SetEngagementTarget(nullptr);
		ClearLastSeenLocation();
		return;
	}

	TArray<AActor*> Perceived;
	GetPerceptionComponent()->GetCurrentlyPerceivedActors(UAISense_Sight::StaticClass(), Perceived);
	Perceived.RemoveAll([Observer, ExcludedActor](AActor* Candidate)
	{
		const ABaseCharacter* Character = Cast<ABaseCharacter>(Candidate);
		return Candidate == ExcludedActor || !IsValid(Character) || Character == Observer
			|| Observer->GetTeamAttitudeTowards(static_cast<const AActor*>(Character)) != ETeamAttitude::Hostile;
	});

	// Keep state listeners for still-perceived corpses, so revival does not require a new sight event.
	if (!PerceivedActorStates) { PerceivedActorStates = MakeShared<FPerceivedActorStateSubscriptions>(); }
	TArray<AActor*> StateObservedActors = Perceived;
	Perceived.RemoveAll([](AActor* Actor) { return !UE::IronicRPG::Combat::IsActorAvailable(Actor); });

	VisibleHostileActors.RemoveAll([&Perceived](const TObjectPtr<AActor>& Candidate)
	{
		return !Perceived.Contains(Candidate.Get());
	});
	// The callback actor is appended first so consecutive sight updates preserve discovery order.
	if (Perceived.Remove(UpdatedActor) > 0 && !VisibleHostileActors.Contains(UpdatedActor))
	{
		VisibleHostileActors.Add(UpdatedActor);
	}
	Perceived.Sort([](const AActor& A, const AActor& B) { return A.GetUniqueID() < B.GetUniqueID(); });
	for (AActor* Candidate : Perceived)
	{
		if (!VisibleHostileActors.Contains(Candidate))
		{
			VisibleHostileActors.Add(Candidate);
		}
	}
	const FEngagementSelectionContext Context = BuildEngagementSelectionContext();
	for (const TObjectPtr<AActor>& Candidate : Context.PartyCombatCandidates) { StateObservedActors.AddUnique(Candidate.Get()); }
	PerceivedActorStates->Sync(*this, StateObservedActors);
	AActor* Selected = SelectEngagementTarget(Context);
	// A policy is expected to be pure, but validate again if a callback changed lifetime or possession.
	if (GetPawn() != Observer) { return; }
	TArray<AActor*> CurrentSight;
	GetPerceptionComponent()->GetCurrentlyPerceivedActors(UAISense_Sight::StaticClass(), CurrentSight);
	VisibleHostileActors.RemoveAll([Observer, &CurrentSight](const TObjectPtr<AActor>& Actor)
	{
		return !UE::IronicRPG::Combat::IsActorAvailable(Actor) || !CurrentSight.Contains(Actor.Get())
			|| Observer->GetTeamAttitudeTowards(Actor.Get()) != ETeamAttitude::Hostile;
	});
	const FEngagementSelectionContext CurrentContext = BuildEngagementSelectionContext();
	const bool bInSnapshot = Context.Candidates.Contains(Selected) || Context.PartyCombatCandidates.Contains(Selected);
	const bool bStillEligible = VisibleHostileActors.Contains(Selected) || CurrentContext.PartyCombatCandidates.Contains(Selected);
	const bool bAllowed = Selected && bInSnapshot && bStillEligible && Selected != Observer
		&& UCombatTerritoryComponent::CanSelect(Observer, Selected)
		&& UE::IronicRPG::Combat::IsActorAvailable(Selected) && Selected->GetWorld() == GetWorld()
		&& Observer->GetTeamAttitudeTowards(static_cast<const AActor*>(Selected)) == ETeamAttitude::Hostile;
	SetEngagementTarget(bAllowed ? Selected : nullptr);
}

FEngagementSelectionContext ARPGAIController::BuildEngagementSelectionContext() const
{
	FEngagementSelectionContext Context;
	Context.Observer = GetPawn();
	Context.Candidates = VisibleHostileActors;
	Context.Candidates.RemoveAll([this](const TObjectPtr<AActor>& Actor) { return !UCombatTerritoryComponent::CanSelect(GetPawn(), Actor.Get()); });
	Context.CurrentTarget = VisibleHostileActors.Contains(CurrentEngagementTarget) ? CurrentEngagementTarget.Get() : nullptr;
	if (UCombatSignalSubsystem* Signals = GetWorld()->GetSubsystem<UCombatSignalSubsystem>())
	{
		Context.PreferredCombatTarget = Signals->QueryCombatTarget(GetPawn());
	}
	const ABaseCharacter* Observer = Cast<ABaseCharacter>(GetPawn());
	if (!Observer) { return Context; }
	Context.bInCombat = Observer->CombatComponent && Observer->CombatComponent->IsInCombat();
	TInlineComponentArray<UActorComponent*> Components(Observer);
	for (const UActorComponent* Component : Components)
	{
		const IEngagementSelectionContextProvider* Provider = Cast<IEngagementSelectionContextProvider>(Component);
		if (!Component->IsRegistered() || !Provider) { continue; }
		TArray<AActor*> PartyCandidates;
		Provider->GetPartyCombatCandidates(PartyCandidates);
		for (AActor* Candidate : PartyCandidates)
		{
			if (Candidate != Observer && UCombatTerritoryComponent::CanSelect(Observer, Candidate)
				&& UE::IronicRPG::Combat::IsActorAvailable(Candidate) && Candidate->GetWorld() == GetWorld()
				&& Observer->GetTeamAttitudeTowards(static_cast<const AActor*>(Candidate)) == ETeamAttitude::Hostile)
			{
				Context.PartyCombatCandidates.AddUnique(Candidate);
			}
		}
		if (Context.bHasCombatSignal) { continue; }
		ECombatSignalKind Kind;
		AActor* Member = nullptr;
		AActor* Hostile = nullptr;
		if (!Provider->GetEngagementCombatSignal(Kind, Member, Hostile) || !IsValid(Member) || Member->GetWorld() != GetWorld()) { continue; }
		if (Hostile && (!UE::IronicRPG::Combat::IsActorAvailable(Hostile) || Hostile->GetWorld() != GetWorld()
			|| Observer->GetTeamAttitudeTowards(static_cast<const AActor*>(Hostile)) != ETeamAttitude::Hostile)) { continue; }
		Context.bHasCombatSignal = true;
		Context.CombatSignalKind = Kind;
		Context.SignalPartyMember = Member;
		Context.SignalHostile = Hostile;
	}
	if (Context.PartyCombatCandidates.Contains(CurrentEngagementTarget)) { Context.CurrentTarget = CurrentEngagementTarget.Get(); }
	if (!UCombatTerritoryComponent::CanSelect(Observer, Context.CurrentTarget)) { Context.CurrentTarget = nullptr; }
	return Context;
}

AActor* ARPGAIController::SelectEngagementTarget_Implementation(const FEngagementSelectionContext& Context) const
{
	if (Context.CurrentTarget && Context.Candidates.Contains(Context.CurrentTarget)) { return Context.CurrentTarget; }
	if (Context.PreferredCombatTarget && Context.Candidates.Contains(Context.PreferredCombatTarget)) { return Context.PreferredCombatTarget; }
	return Context.Candidates.IsEmpty() ? nullptr : Context.Candidates[0].Get();
}

void ARPGAIController::RefreshEngagementTarget()
{
	if (!HasAuthority() || !GetPawn() || bEvaluatingEngagementSelection) { return; }
	HandlePerceivedActorStateChanged();
}

void ARPGAIController::HandlePerceivedActorStateChanged()
{
	if (!GetPawn()) { return; }
	AActor* Previous = CurrentEngagementTarget.Get();
	const TArray<TObjectPtr<AActor>> PreviousCandidates = VisibleHostileActors;
	RefreshVisibleHostiles();
	if ((Previous != CurrentEngagementTarget || PreviousCandidates != VisibleHostileActors)
		&& StateTreeComponent->GetStateTreeRunStatus() == EStateTreeRunStatus::Running)
	{
		StateTreeComponent->SendStateTreeEvent(TAG_StateTreePerceptionChanged);
	}
}

void ARPGAIController::OnTargetDetected(AActor* Actor, FAIStimulus Stimulus)
{
	if (!GetPawn())
	{
		return;
	}
	RefreshVisibleHostiles(Stimulus.Type == UAISense::GetSenseID(UAISense_Sight::StaticClass()) ? Actor : nullptr);
	if (StateTreeComponent->GetStateTreeRunStatus() == EStateTreeRunStatus::Running)
	{
		StateTreeComponent->SendStateTreeEvent(TAG_StateTreePerceptionChanged);
	}
}

void ARPGAIController::OnEngagementTargetEndPlay(AActor* Actor, EEndPlayReason::Type EndPlayReason)
{
	if (Actor != CurrentEngagementTarget || !GetPawn())
	{
		return;
	}
	ClearLastSeenLocation();
	GetPerceptionComponent()->ForgetActor(Actor);
	RefreshVisibleHostiles(nullptr, Actor);
	if (StateTreeComponent->GetStateTreeRunStatus() == EStateTreeRunStatus::Running)
	{
		StateTreeComponent->SendStateTreeEvent(TAG_StateTreePerceptionChanged);
	}
}
