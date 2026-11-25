// Copyright Ironic Studio. All Rights Reserved.
#include "Characters/BaseCharacter.h"
#include "Characters/Components/CharacterAbilitySystemComponent.h"
#include "Abilities/AbilityAsset.h"

TArray<FAbilitySelectionCandidate> URPGAbilitySystemComponent::GetAbilitySelectionCandidates(EAbilitySelectionSource Source) const
{
	TArray<FAbilitySelectionCandidate> Result;
	if (Source != EAbilitySelectionSource::Equipped && Source != EAbilitySelectionSource::Learned) { return Result; }
	// CanActivateAbility may call game code; never retain map iterators across it.
	TArray<FAbilityData> Records;
	LearnedAbilities.GenerateValueArray(Records);
	for (const FAbilityData& Record : Records)
	{
		if (!Record.AbilityId.IsValid() || !IsValid(Record.AbilityAsset) || !Record.AbilityAsset->GetbCanBeUsedByAI()) { continue; }
		FAbilitySelectionCandidate Candidate;
		Candidate.AbilityData = Record;
		Candidate.AbilityTags = Record.AbilityAsset->GetAbilityTags();
		for (const auto& Pair : EquippedAbilities)
		{
			if (Pair.Value == Record.AbilityId && Pair.Key.IsValid()) { Candidate.EquippedInputTags.AddTag(Pair.Key); }
		}
		Candidate.bIsEquipped = !Candidate.EquippedInputTags.IsEmpty();
		if (Source == EAbilitySelectionSource::Equipped && !Candidate.bIsEquipped) { continue; }
		const FGameplayAbilitySpec* Spec = FindAbilitySpecFromHandle(Record.AbilitySpecHandle);
		if (!Spec || !IsValid(Spec->Ability) || Spec->PendingRemove) { continue; }
		Candidate.AbilityData.Level = Spec->Level;
		Candidate.bIsActive = Spec->IsActive();
		const UGameplayAbility* Ability = Spec->GetPrimaryInstance() ? Spec->GetPrimaryInstance() : Spec->Ability.Get();
		const FGameplayAbilityActorInfo* Info = AbilityActorInfo.Get();
		Candidate.bCanActivate = !Candidate.bIsActive && Info && Info->AvatarActor.IsValid()
			&& Ability->CanActivateAbility(Spec->Handle, Info);
		Result.Add(MoveTemp(Candidate));
	}
	// A map's iteration order is not a gameplay selection policy.
	Result.Sort([](const FAbilitySelectionCandidate& A, const FAbilitySelectionCandidate& B)
	{
		return A.AbilityData.AbilityId.ToString() < B.AbilityData.AbilityId.ToString();
	});
	return Result;
}

FAbilitySelectionContext ABaseCharacter::BuildAbilitySelectionContext(AActor* TargetActor, EAbilitySelectionSource Source) const
{
	FAbilitySelectionContext Context;
	Context.Character = const_cast<ABaseCharacter*>(this);
	Context.TargetActor = TargetActor;
	Context.Source = Source;
	if (bCharacterEndedPlay || IsActorBeingDestroyed() || !IsValid(AbilitySystemComponent)
		|| (TargetActor && (!IsValid(TargetActor) || TargetActor->IsActorBeingDestroyed() || TargetActor->GetWorld() != GetWorld())))
	{
		return Context;
	}
	if (!AbilitySystemComponent->AbilityActorInfo.IsValid() || AbilitySystemComponent->AbilityActorInfo->AvatarActor.Get() != this)
	{
		return Context;
	}
	Context.Candidates = AbilitySystemComponent->GetAbilitySelectionCandidates(Source);
	return Context;
}

FRPGId ABaseCharacter::SelectAbility_Implementation(const FAbilitySelectionContext& Context) const
{
	for (const FAbilitySelectionCandidate& Candidate : Context.Candidates)
	{
		if (Candidate.bCanActivate) { return Candidate.AbilityData.AbilityId; }
	}
	return FRPGId();
}

bool ABaseCharacter::EvaluateAbilitySelection(AActor* TargetActor, EAbilitySelectionSource Source, FRPGId& OutAbilityId) const
{
	OutAbilityId = FRPGId();
	if (bEvaluatingAbilitySelection) { return false; }
	TGuardValue<bool> Guard(bEvaluatingAbilitySelection, true);
	const FAbilitySelectionContext Context = BuildAbilitySelectionContext(TargetActor, Source);
	if (Context.Candidates.IsEmpty()) { return false; }
	const TWeakObjectPtr<URPGAbilitySystemComponent> OriginalASC = AbilitySystemComponent;
	const uint32 Generation = CharacterDataGeneration;
	const FRPGId SelectedId = SelectAbility(Context);
	const FAbilitySelectionCandidate* Selected = Context.Candidates.FindByPredicate([SelectedId](const FAbilitySelectionCandidate& Candidate)
	{
		return Candidate.AbilityData.AbilityId == SelectedId;
	});
	if (!SelectedId.IsValid() || !Selected || AbilitySystemComponent != OriginalASC.Get() || Generation != CharacterDataGeneration)
	{
		return false;
	}
	const FAbilitySelectionContext Current = BuildAbilitySelectionContext(TargetActor, Source);
	for (const FAbilitySelectionCandidate& Candidate : Current.Candidates)
	{
		if (Candidate.AbilityData.AbilityId == SelectedId && Candidate.bCanActivate
			&& Candidate.AbilityData.AbilitySpecHandle == Selected->AbilityData.AbilitySpecHandle)
		{
			OutAbilityId = SelectedId;
			return true;
		}
	}
	return false;
}
