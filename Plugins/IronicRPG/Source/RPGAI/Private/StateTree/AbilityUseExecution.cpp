// Copyright Ironic Studio. All Rights Reserved.
#include "StateTree/AbilityUseExecution.h"
#include "StateTree/MeleeAbilityExecution.h"
#include "Controllers/RPGAIController.h"
#include "Characters/CombatActorValidation.h"
#include "Targeting/CombatTargetingLibrary.h"
#include "GameFramework/Character.h"
#include "Tasks/AITask_MoveTo.h"

bool FAbilityUseExecution::IsRequestCurrent() const
{
	const auto* Component = ASC.Get();
	const auto* Pawn = Character.Get();
	const FAbilityData* Learned = Component ? Component->GetLearnedAbilities().Find(Id) : nullptr;
	return Component && Component->IsRegistered() && Pawn && Controller.IsValid() && Controller->GetPawn() == Pawn && Pawn->GetController() == Controller.Get()
		&& UE::IronicRPG::Combat::IsActorAvailable(Pawn) && Component->AbilityActorInfo.IsValid()
		&& Component->AbilityActorInfo->AvatarActor.Get() == Pawn && Component->GetActorInfoGeneration() == ActorInfoGeneration && Learned && Learned->AbilitySpecHandle == Spec
		&& Learned->AbilityAsset == Asset.Get();
}

EStateTreeRunStatus FAbilityUseExecution::Begin(AAIController* InController, FRPGId AbilityId, const FAbilityTargetContext& Input)
{
	Controller = InController;
	Character = IsValid(InController) ? Cast<ACharacter>(InController->GetPawn()) : nullptr;
	ASC = Character.IsValid() ? Character->FindComponentByClass<URPGAbilitySystemComponent>() : nullptr;
	Id = AbilityId;
	auto Fail = [this](EMeleeAttackFailure Reason)
	{
		State.FailureReason = Reason;
		Status = EStateTreeRunStatus::Failed;
		UE::IronicRPG::AbilityUse::FPreparationAccess::Cancel(State);
		return Status;
	};
	if (!Character.IsValid() || !Character->HasAuthority() || !ASC.IsValid()) { return Fail(EMeleeAttackFailure::InvalidContext); }
	const FAbilityData* Learned = ASC->GetLearnedAbilities().Find(Id);
	if (!Learned || !Learned->AbilityAsset)
	{
		return Fail(EMeleeAttackFailure::AbilityUnavailable);
	}
	const FAbilityData Selected = *Learned;
	Spec = Selected.AbilitySpecHandle;
	ActorInfoGeneration = ASC->GetActorInfoGeneration();
	Asset.Reset(Selected.AbilityAsset.Get());
	if (!IsRequestCurrent()) { return Fail(EMeleeAttackFailure::OwnerUnavailable); }
	if (!UE::IronicRPG::Melee::FindReadyAbility(*ASC, Id)) { return Fail(EMeleeAttackFailure::AbilityUnavailable); }
	if (!IsRequestCurrent()) { return Fail(EMeleeAttackFailure::OwnerUnavailable); }
	const FAbilityPreparationSettings Settings = Asset->GetPreparationSettings();
	if (!Settings.IsConfigurationValid() || !FMath::IsFinite(Asset->GetStartRange()) || Asset->GetStartRange() <= 0.0f
		|| (Asset->GetTargetingProfile() && (!Asset->GetTargetingProfile()->IsConfigurationValid()
			|| Asset->GetStartRange() > Asset->GetTargetingProfile()->AcquisitionRange)))
	{
		return Fail(EMeleeAttackFailure::InvalidConfiguration);
	}
	FAbilityTargetSelectionContext Selection;
	Selection.SourceActor = Character.Get();
	Selection.Ability = Selected;
	auto* RPGController = Cast<ARPGAIController>(InController);
	Selection.EngagementTarget = RPGController ? RPGController->CurrentEngagementTarget.Get() : nullptr;
	const auto BuildCandidates = [&](AActor* Explicit, bool bExplicit)
	{
		TArray<TObjectPtr<AActor>> Candidates;
		if (const UCombatTargetingProfile* Profile = Asset->GetTargetingProfile())
		{
			FCombatTargetingContext Query;
			Query.SourceActor = Character.Get();
			Query.QueryOrigin = Character->GetActorLocation();
			Query.AimDirection = Character->GetActorForwardVector();
			Query.CandidateSource = bExplicit ? ECombatCandidateSource::ExplicitCandidates : ECombatCandidateSource::NearbyOverlap;
			Query.ExplicitCandidates = { Explicit };
			const auto Result = UCombatTargetingLibrary::QueryPreparationTargets(Profile, Query);
			for (const auto& Candidate : Result.Candidates)
			{
				if (Settings.Strategy == EAbilityPreparationStrategy::Melee
					|| (Candidate.Distance <= Asset->GetStartRange()
					&& UCombatTargetingLibrary::ValidateTarget(Profile, Query, Candidate.Actor.Get()))) { Candidates.Add(Candidate.Actor.Get()); }
			}
		}
		else
		{
			AActor* Actor = bExplicit ? Explicit : Selection.EngagementTarget.Get();
			if (UE::IronicRPG::Combat::IsActorAvailable(Actor) && Actor->GetWorld() == Character->GetWorld()
				&& (Settings.Strategy != EAbilityPreparationStrategy::Immediate
					|| FVector::DistSquared2D(Actor->GetActorLocation(), Character->GetActorLocation()) <= FMath::Square(Asset->GetStartRange()))) { Candidates.Add(Actor); }
		}
		return Candidates;
	};
	FAbilityTargetContext Resolved = Input;
	if (Input.Mode == EAbilityTargetMode::Auto)
	{
		if (Input.Actor) { return Fail(EMeleeAttackFailure::InvalidConfiguration); }
		if (Settings.Strategy == EAbilityPreparationStrategy::Immediate && !Asset->GetTargetingProfile() && !Asset->GetbRequiresActionTarget())
		{
			Resolved.Mode = EAbilityTargetMode::NoExternalTarget;
		}
		else
		{
			Selection.Candidates = BuildCandidates(nullptr, false);
			if (RPGController) { Resolved = RPGController->SelectAbilityTarget(Selection); }
			else if (!Selection.Candidates.IsEmpty())
			{
				Resolved.Mode = EAbilityTargetMode::Actor;
				Resolved.Actor = Selection.Candidates[0];
			}
			if (!IsRequestCurrent()) { return Fail(EMeleeAttackFailure::OwnerUnavailable); }
			if (Resolved.Mode == EAbilityTargetMode::Actor && !Selection.Candidates.Contains(Resolved.Actor))
			{
				return Fail(EMeleeAttackFailure::NoTarget);
			}
		}
	}
	if (!IsRequestCurrent()) { return Fail(EMeleeAttackFailure::OwnerUnavailable); }
	if (Resolved.Mode == EAbilityTargetMode::Actor)
	{
		if (!BuildCandidates(Resolved.Actor, true).Contains(Resolved.Actor)) { return Fail(EMeleeAttackFailure::NoTarget); }
	}
	else if (Resolved.Mode != EAbilityTargetMode::NoExternalTarget || Resolved.Actor || Asset->GetbRequiresActionTarget()
		|| Settings.Strategy != EAbilityPreparationStrategy::Immediate) { return Fail(EMeleeAttackFailure::NoTarget); }
	Target = Resolved.Actor;
	State.bSkillDriven = true;
	State.bImmediate = Settings.Strategy == EAbilityPreparationStrategy::Immediate;
	State.RequestedTarget = Resolved;
	State.AIController = InController;
	State.AbilityId = Id;
	State.TargetActor = Resolved.Actor;
	State.AttackRange = Asset->GetStartRange();
	State.ApproachSpeed = Settings.ApproachSpeed;
	State.ApproachTimeout = Settings.ApproachTimeout;
	State.ExecutionTimeout = Settings.ExecutionTimeout;
	State.MoveUpdateInterval = Settings.MoveUpdateInterval;
	State.FacingTolerance = Settings.FacingTolerance;
	State.SlotPadding = Settings.SlotPadding;
	Status = UE::IronicRPG::AbilityUse::FPreparationAccess::Begin(State);
	return Status;
}

EStateTreeRunStatus FAbilityUseExecution::Tick(float DeltaTime)
{
	if (Status != EStateTreeRunStatus::Running) { return Status; }
	if (!IsRequestCurrent())
	{
		State.FailureReason = EMeleeAttackFailure::OwnerUnavailable;
		Status = EStateTreeRunStatus::Failed;
		UE::IronicRPG::AbilityUse::FPreparationAccess::Cancel(State);
		return Status;
	}
	Status = UE::IronicRPG::AbilityUse::FPreparationAccess::Update(State, DeltaTime);
	return Status;
}

void FAbilityUseExecution::Cancel()
{
	if (Status == EStateTreeRunStatus::Running) { State.FailureReason = EMeleeAttackFailure::Cancelled; Status = EStateTreeRunStatus::Failed; }
	UE::IronicRPG::AbilityUse::FPreparationAccess::Cancel(State);
}

EAbilityUseFailure FAbilityUseExecution::GetFailure() const
{
	switch (State.FailureReason)
	{
#define MAP_FAILURE(Name) case EMeleeAttackFailure::Name: return EAbilityUseFailure::Name;
	MAP_FAILURE(None) MAP_FAILURE(InvalidConfiguration) MAP_FAILURE(InvalidContext) MAP_FAILURE(NoTarget)
	MAP_FAILURE(TargetChanged) MAP_FAILURE(OwnerUnavailable) MAP_FAILURE(AbilityUnavailable) MAP_FAILURE(ActivationFailed)
	MAP_FAILURE(ExecutionTimeout) MAP_FAILURE(Cancelled) MAP_FAILURE(NavigationUnavailable) MAP_FAILURE(TokenUnavailable)
#undef MAP_FAILURE
	case EMeleeAttackFailure::ApproachTimeout: return EAbilityUseFailure::PreparationTimeout;
	}
	return EAbilityUseFailure::InvalidConfiguration;
}

void FAbilityUseExecution::AddReferencedObjects(FReferenceCollector& Collector)
{
	Collector.AddReferencedObject(State.MoveTask);
}
