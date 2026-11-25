// Copyright Ironic Studio. All Rights Reserved.
#pragma once
#include "Characters/Components/CharacterAbilitySystemComponent.h"
#include "Abilities/GameplayAbility.h"
#include "Abilities/AbilityAsset.h"
#include "Abilities/RPGGameplayAbility.h"

/** Owns subscriptions for exactly the activation started by this action; callbacks never reference StateTree instance memory. */
struct FMeleeAbilityExecution : TSharedFromThis<FMeleeAbilityExecution>
{
public:
	~FMeleeAbilityExecution() { Detach(); }

	void Detach()
	{
		if (URPGAbilitySystemComponent* Component = ASC.Get())
		{
			Component->AbilityActivatedCallbacks.Remove(ActivatedHandle);
			Component->OnAbilityEnded.Remove(EndedHandle);
		}
		ActivatedHandle.Reset();
		EndedHandle.Reset();
	}

	bool Start(URPGAbilitySystemComponent& Component, const FRPGId& Id, FGameplayAbilitySpecHandle Handle, const FAbilityTargetContext* Target = nullptr)
	{
		RequestId = Target ? FGuid::NewGuid() : FGuid();
		ASC = &Component;
		SpecHandle = Handle;
		const TWeakPtr<FMeleeAbilityExecution> Weak = AsShared();
		ActivatedHandle = Component.AbilityActivatedCallbacks.AddLambda([Weak](UGameplayAbility* Ability)
		{
			if (const TSharedPtr<FMeleeAbilityExecution> State = Weak.Pin())
			{
				if (State->bStarting && Ability && Ability->GetCurrentAbilitySpecHandle() == State->SpecHandle && !State->bStarted
					&& (!State->RequestId.IsValid() || (Cast<URPGGameplayAbility>(Ability)
						&& Cast<URPGGameplayAbility>(Ability)->IsActivationForRequest(State->RequestId))))
				{
					State->ActiveAbility = Ability;
					State->bStarted = true;
				}
			}
		});
		EndedHandle = Component.OnAbilityEnded.AddLambda([Weak](const FAbilityEndedData& End)
		{
			if (const TSharedPtr<FMeleeAbilityExecution> State = Weak.Pin())
			{
				if (State->bStarted && !State->bEnded && End.AbilitySpecHandle == State->SpecHandle
					&& End.AbilityThatEnded == State->ActiveAbility.Get())
				{
					State->bEnded = true;
					State->bCancelled = End.bWasCancelled;
				}
			}
		});
		bStarting = true;
		const bool bActivated = Target ? Component.TryActivateAbilityWithTarget(Id, *Target, RequestId) : Component.TryActivateAbilityById(Id, false);
		bStarting = false;
		return bActivated && bStarted;
	}

	void CancelOwnedAbility()
	{
		Detach();
		UGameplayAbility* Ability = ActiveAbility.Get();
		if (bStarted && !bEnded && Ability && Ability->IsActive() && Ability->GetCurrentAbilitySpecHandle() == SpecHandle)
		{
			Ability->CancelAbility(SpecHandle, Ability->GetCurrentActorInfo(), Ability->GetCurrentActivationInfo(), true);
		}
	}

public:
	TWeakObjectPtr<URPGAbilitySystemComponent> ASC;
	TWeakObjectPtr<UGameplayAbility> ActiveAbility;
	FGameplayAbilitySpecHandle SpecHandle;
	FGuid RequestId;
	FDelegateHandle ActivatedHandle;
	FDelegateHandle EndedHandle;
	bool bStarting = false;
	bool bStarted = false;
	bool bEnded = false;
	bool bCancelled = false;
};

namespace UE::IronicRPG::Melee
{
	inline bool GetAttackTokenCost(const URPGAbilitySystemComponent& ASC, const FRPGId& Id, int32& OutCost)
	{
		const FAbilityData* Data = ASC.GetLearnedAbilities().Find(Id);
		if (!Data || !Data->AbilityAsset) { return false; }
		OutCost = Data->AbilityAsset->GetbRequiresAttackToken() ? Data->AbilityAsset->GetAttackTokenCost() : 0;
		return OutCost >= 0 && (!Data->AbilityAsset->GetbRequiresAttackToken() || OutCost > 0);
	}
	inline FGameplayAbilitySpec* FindReadyAbility(URPGAbilitySystemComponent& ASC, const FRPGId& Id)
	{
		FScopedAbilityListLock ListLock(ASC);
		if (!ASC.CanUseAbilityByAI(Id)) { return nullptr; }
		const FAbilityData* Learned = ASC.GetLearnedAbilities().Find(Id);
		FGameplayAbilitySpec* Spec = Learned ? ASC.FindAbilitySpecFromHandle(Learned->AbilitySpecHandle) : nullptr;
		if (!Spec || !Spec->Ability || Spec->PendingRemove || Spec->IsActive()
			|| (Spec->Ability->GetInstancingPolicy() != EGameplayAbilityInstancingPolicy::InstancedPerActor
			&& Spec->Ability->GetInstancingPolicy() != EGameplayAbilityInstancingPolicy::InstancedPerExecution))
		{
			return nullptr;
		}
		const FGameplayAbilityActorInfo* Info = ASC.AbilityActorInfo.Get();
		// Asset-driven costs and activation tags live on the per-actor instance in RPGCore.
		const UGameplayAbility* Ability = Spec->GetPrimaryInstance() ? Spec->GetPrimaryInstance() : Spec->Ability.Get();
		const bool bReady = Info && Info->AvatarActor.IsValid() && Ability->CanActivateAbility(Spec->Handle, Info);
		return bReady && !Spec->PendingRemove && !Spec->IsActive() && ASC.CanUseAbilityByAI(Id) ? Spec : nullptr;
	}
}
