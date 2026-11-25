// Copyright Ironic Studio. All Rights Reserved.
#include "Abilities/RPGGameplayAbility.h"
#include "Targeting/CombatTargetingLibrary.h"
#include "Targeting/AbilityTask_AimAtActionTarget.h"
#include "Characters/BaseCharacter.h"
#include "Characters/Components/CharacterAbilitySystemComponent.h"
#include "Characters/CombatActorValidation.h"
#include "Characters/CombatSignalSubsystem.h"
#include "Controllers/RPGAIController.h"
#include "Controllers/RPGPlayerController.h"

bool URPGGameplayAbility::AcquireActionTarget()
{
	ABaseCharacter* Avatar = GetAvatarBaseCharacter();
	if (!Avatar || !Avatar->HasAuthority() || !UE::IronicRPG::Combat::IsActorAvailable(Avatar)) { return false; }
	const uint64 Serial = RPGActivationSerial;
	ActionSource = Avatar;
	ActionController = Avatar->GetController();
	// Capture AI identity before calling any overridable code.
	const ARPGAIController* AI = Cast<ARPGAIController>(Avatar->GetController());
	const TWeakObjectPtr<AActor> AITarget = AI ? AI->CurrentEngagementTarget : nullptr;
	FCombatTargetingContext Context = Avatar->BuildAbilityTargetingContext();
	if (!IsActive() || RPGActivationSerial != Serial || Avatar != GetAvatarBaseCharacter() || Avatar->GetController() != ActionController.Get()) { return false; }
	Context.SourceActor = Avatar;
	ActionDirection = Context.AimDirection;
	bActionTargetFromPlayerView = false;
	if (Cast<AAIController>(Avatar->GetController()))
	{
		if (!AI || AI->CurrentEngagementTarget != AITarget) { return false; }
		Context.bUsePlayerView = false;
		Context.CandidateSource = ECombatCandidateSource::ExplicitCandidates;
		Context.ExplicitCandidates = { AITarget.Get() };
		Context.PreferredTarget = AITarget.Get();
		Context.PreferredPolicy = ECombatTargetPreference::Require;
	}
	else if (auto* Signals = Avatar->GetWorld()->GetSubsystem<UCombatSignalSubsystem>())
	{
		if (Signals->IsCombatTargetPinned(Avatar))
		{
			AActor* Pinned = Signals->QueryCombatTarget(Avatar);
			if (!Context.bUsePlayerView || UCombatTargetingLibrary::ValidateTargetEligibility(AbilityAsset->GetTargetingProfile(), Context, Pinned))
			{
				Context.PreferredTarget = Pinned;
				Context.PreferredPolicy = ECombatTargetPreference::Require;
			}
			else
			{
				Context.PreferredTarget = nullptr;
				Context.PreferredPolicy = ECombatTargetPreference::None;
			}
		}
		else if (!Context.bUsePlayerView && Context.PreferredPolicy == ECombatTargetPreference::None)
		{
			Context.PreferredTarget = Signals->QueryCombatTarget(Avatar);
			Context.PreferredPolicy = ECombatTargetPreference::Prefer;
		}
	}
	bActionTargetFromPlayerView = Context.bUsePlayerView;
	const auto Result = UCombatTargetingLibrary::QueryTargets(AbilityAsset->GetTargetingProfile(), Context);
	if (Context.bUsePlayerView)
	{
		if (auto* Player = Cast<ARPGPlayerController>(Avatar->GetController()))
		{
			Player->RecordSoftTargetSelection(AbilityAsset->GetTargetingProfile(), Result.Candidates.IsEmpty() ? nullptr : Result.Candidates[0].Actor.Get());
		}
	}
	if (Result.Status == ECombatTargetQueryStatus::InvalidProfile || Result.Status == ECombatTargetQueryStatus::InvalidContext) { return false; }
	if (!Result.Candidates.IsEmpty()) { ActionTarget = Result.Candidates[0].Actor; }
	return IsActionTargetCurrent();
}

bool URPGGameplayAbility::IsActionTargetCurrent() const
{
	ABaseCharacter* Avatar = ActionSource.Get();
	if (!Avatar || Avatar != GetAvatarBaseCharacter() || Avatar->GetController() != ActionController.Get()
		|| !UE::IronicRPG::Combat::IsActorAvailable(Avatar)) { return false; }
	if (bHasRequestedActionTarget)
	{
		const auto* ASC = Cast<URPGAbilitySystemComponent>(GetAbilitySystemComponentFromActorInfo());
		if (!AbilityAsset || !ASC || ASC->GetActorInfoGeneration() != ActionActorInfoGeneration) { return false; }
		if (bRequestedNoExternalTarget) { return !ActionTarget.IsValid() && !AbilityAsset->GetbRequiresActionTarget(); }
		if (!UE::IronicRPG::Combat::IsActorAvailable(ActionTarget.Get()) || ActionTarget->GetWorld() != Avatar->GetWorld()) { return false; }
		const float Range = AbilityAsset->GetStartRange();
		if (!FMath::IsFinite(Range) || Range <= 0.0f
			|| FVector::DistSquared2D(Avatar->GetActorLocation(), ActionTarget->GetActorLocation()) > FMath::Square(Range)) { return false; }
		if (!AbilityAsset->GetTargetingProfile()) { return true; }
		FCombatTargetingContext Requested;
		Requested.SourceActor = Avatar;
		Requested.QueryOrigin = Avatar->GetActorLocation();
		Requested.AimDirection = Avatar->GetActorForwardVector();
		Requested.ExplicitCandidates = { ActionTarget.Get() };
		return UCombatTargetingLibrary::ValidateTarget(AbilityAsset->GetTargetingProfile(), Requested, ActionTarget.Get());
	}
	const bool bAI = Cast<AAIController>(ActionController.Get()) != nullptr;
	if (!ActionTarget.IsValid()) { return !bAI && !AbilityAsset->GetbRequiresActionTarget(); }
	if (bAI)
	{
		const auto* Controller = Cast<ARPGAIController>(ActionController.Get());
		if (!Controller || Controller->CurrentEngagementTarget.Get() != ActionTarget.Get()) { return false; }
		const float Range = AbilityAsset->GetStartRange();
		if (!FMath::IsFinite(Range) || Range <= 0.0f || FVector::DistSquared2D(Avatar->GetActorLocation(), ActionTarget->GetActorLocation()) > FMath::Square(Range))
		{
			return false;
		}
	}
	FCombatTargetingContext Context;
	Context.SourceActor = Avatar;
	Context.QueryOrigin = Avatar->GetActorLocation();
	Context.AimDirection = ActionDirection;
	Context.ExplicitCandidates = { ActionTarget.Get() };
	return bActionTargetFromPlayerView
		? UCombatTargetingLibrary::ValidateTargetEligibility(AbilityAsset->GetTargetingProfile(), Context, ActionTarget.Get())
		: UCombatTargetingLibrary::ValidateTarget(AbilityAsset->GetTargetingProfile(), Context, ActionTarget.Get());
}

UAbilityTask_AimAtActionTarget* URPGGameplayAbility::StartActionTargetAim()
{
	if (ActionAimTask) { ActionAimTask->EndTask(); ActionAimTask = nullptr; }
	if (!IsActive() || bIsEndingRPGAbility || !AbilityAsset || !AbilityAsset->GetTargetingProfile()
		|| !AbilityAsset->GetAimAssistSettings().bEnabled || !IsActionTargetCurrent() || !ActionTarget.IsValid()) { return nullptr; }
	ActionAimTask = UAbilityTask_AimAtActionTarget::Create(this, ActionTarget.Get(), AbilityAsset->GetTargetingProfile(), AbilityAsset->GetAimAssistSettings());
	UAbilityTask_AimAtActionTarget* Task = ActionAimTask;
	Task->ReadyForActivation();
	return Task;
}

void URPGGameplayAbility::StopActionTargetAim()
{
	if (ActionAimTask) { ActionAimTask->CloseTracking(); }
}

void URPGGameplayAbility::PrepareForPlayerControlHandoff(AController* NewController)
{
	ABaseCharacter* Avatar = GetAvatarBaseCharacter();
	if (!IsActive() || bIsEndingRPGAbility || !Avatar || !Avatar->IsPlayerControlHandoffInProgress()
		|| !IsValid(NewController) || !NewController->IsPlayerController()) { return; }
	const uint64 Serial = RPGActivationSerial;
	const auto IsSameActivation = [this, Serial]() { return IsActive() && !bIsEndingRPGAbility && RPGActivationSerial == Serial; };
	// Aim saved the AI preparation flags. Release it before that outer scope restores the player's baseline.
	if (ActionAimTask)
	{
		UAbilityTask_AimAtActionTarget* Previous = ActionAimTask;
		ActionAimTask = nullptr;
		Previous->EndTask();
	}
	if (!IsSameActivation()) { return; }
	StopActionTargetApproach();
	if (!IsSameActivation()) { return; }
	StopActionTargetContact();
	if (!IsSameActivation()) { return; }
	if (ActionSource.Get() == Avatar) { ActionController = NewController; }
	// Keep the target, casting lock, phase identity and attempt budgets; possession does not restart a skill.
}
