// Copyright Ironic Studio. All Rights Reserved.


#include "Abilities/RPGGameplayAbility.h"
#include "Targeting/AbilityTask_AimAtActionTarget.h"
#include "Targeting/AbilityTask_MeleeContactWindow.h"
#include "Targeting/CombatTargetingLibrary.h"
#include "Characters/CombatSignalSubsystem.h"
#include "Controllers/RPGAIController.h"
#include "Characters/CombatActorValidation.h"
#include "Characters/Components/CombatComponent.h"
#include "AbilitySystemGlobals.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "Abilities/RPGAbilitySystemComponent.h"
#include "Characters/Attributes/RPGAttributeSet.h"
#include "Abilities/Tasks/AbilityTask_WaitGameplayEvent.h"
#include "Abilities/AnimNotify_TriggerEffect.h"

#include "Characters/BaseCharacter.h"
#include "Characters/CharacterAsset.h"
#include "Characters/Components/RPGCharacterMovementComponent.h"

#include "Assets/RPGAssetLibrary.h"

#include "Kismet/KismetSystemLibrary.h"

UE_DEFINE_GAMEPLAY_TAG_COMMENT(Ability_Cooldown, "Ability.Cooldown", "This tag is used for ability cooldown.")

UE_DEFINE_GAMEPLAY_TAG_COMMENT(Ability_Data_EffectSpecIndex, "Ability.Data.EffectSpecIndex", "Index of the ability effect spec used by RPG execution calculation.")

URPGAbilitySystemComponent* URPGGameplayAbility::GetRPGAbilitySystemComponentFromActorInfo() const
{
	return CurrentActorInfo ? Cast<URPGAbilitySystemComponent>(CurrentActorInfo->AbilitySystemComponent.Get()) : nullptr;
}

ABaseCharacter* URPGGameplayAbility::GetAvatarBaseCharacter() const
{
	return CurrentActorInfo ? Cast<ABaseCharacter>(CurrentActorInfo->AvatarActor.Get()) : nullptr;
}
void URPGGameplayAbility::InitAbilityFrom(const UAbilityAsset* InAbilityAsset)
{
	if (!InAbilityAsset)
	{
		UE_LOG(LogTemp, Warning, TEXT("URPGGameplayAbility initialized with a null asset!"));
		return;
	}

	// Get asset Id
	AbilityAsset = InAbilityAsset;

	// Get effect specs from asset
	for (FAbilityEffectSpec Formula : InAbilityAsset->GetEffectSpecs())
	{
		Formula.TargetResolver = DuplicateObject<UAbilityTargetResolver>(
			Formula.TargetResolver,
			this // Set GA as the outer
		);

		EffectSpecs.Add(Formula);
	}

	// Initialize ability cost spec from asset
	AbilityCostSpec = InAbilityAsset->GetDefaultCostSpec();

	// Initialize movement and cancelable properties from asset
	bCanMoveWhileCasting = InAbilityAsset->GetbCanMoveWhileCasting();
	bIsCancelable = InAbilityAsset->GetbCanBeInterrupted();

	// Initialize ability tags from asset
	AbilityTags.AppendTags(InAbilityAsset->GetAbilityTags());
	CancelAbilitiesWithTag.AppendTags(InAbilityAsset->GetCancelWithTags());
	BlockAbilitiesWithTag.AppendTags(InAbilityAsset->GetBlockWithTags());
	ActivationOwnedTags.AppendTags(InAbilityAsset->GetActivationOwnedTags());
	ActivationRequiredTags.AppendTags(InAbilityAsset->GetActivationRequiredTags());
	ActivationBlockedTags.AppendTags(InAbilityAsset->GetActivationBlockedTags());
	SourceRequiredTags.AppendTags(InAbilityAsset->GetSourceRequiredTags());
	SourceBlockedTags.AppendTags(InAbilityAsset->GetSourceBlockedTags());
	TargetRequiredTags.AppendTags(InAbilityAsset->GetTargetRequiredTags());
	TargetBlockedTags.AppendTags(InAbilityAsset->GetTargetBlockedTags());

}

void URPGGameplayAbility::PreLoadRequiredAnimations() const
{
	if (!AbilityAsset)
	{
		return;
	}

	if (ABaseCharacter* Avatar = Cast<ABaseCharacter>(GetCurrentActorInfo()->AvatarActor.Get()))
	{
		for (const FGameplayTagContainer& MontageTagContainer : AbilityAsset->GetRequireAnimTagContainers())
		{
			FCharacterAnimInput InputStruct;
			InputStruct.AnimTagContainer = MontageTagContainer;

			FCharacterAnimEntry OutputStruct;

			Avatar->GetCharacterAnimEntry(InputStruct, OutputStruct);

			if (!OutputStruct.Montage.IsNull())
			{
				UAssetManager::GetStreamableManager().RequestAsyncLoad(
					OutputStruct.Montage.ToSoftObjectPath(),
					FStreamableDelegate::CreateLambda([WeakThis = TWeakObjectPtr<const URPGGameplayAbility>(this)]()
						{
							if (!WeakThis.IsValid())
							{
								return;
							}

							UE_LOG(LogTemp, Log, TEXT("Preloaded montage for ability: %s"), *WeakThis->GetName());
						})
				);
			}
		}
	}
}

URPGGameplayAbility::URPGGameplayAbility(const FObjectInitializer& ObjectInitializer)
	:Super(ObjectInitializer)
{
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
}

void URPGGameplayAbility::PreActivate(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, FOnGameplayAbilityEnded::FDelegate* OnGameplayAbilityEndedDelegate,
	const FGameplayEventData* TriggerEventData)
{
	URPGAbilitySystemComponent* ASC = ActorInfo ? Cast<URPGAbilitySystemComponent>(ActorInfo->AbilitySystemComponent.Get()) : nullptr;
	const FGameplayTag InputTag = ASC && !TriggerEventData ? ASC->ConsumeActivationInputTag(Handle) : FGameplayTag();
	if (IsInstantiated())
	{
		ActivationInputTag = InputTag;
		DeathPresentationSource.Reset();
		DeathPresentationRequestId.Invalidate();
		if (AActor* Avatar = ActorInfo ? ActorInfo->AvatarActor.Get() : nullptr; Avatar && TriggerEventData)
		{
			if (auto* Combat = Avatar->FindComponentByClass<UCombatComponent>())
			{
				DeathPresentationRequestId = Combat->ClaimDeathPresentation(TriggerEventData->EventTag);
				if (DeathPresentationRequestId.IsValid()) { DeathPresentationSource = Combat; }
			}
		}
	}
	// Snapshot before activation-owned tags, cancellation, or activated callbacks can re-enter gameplay.
	Super::PreActivate(Handle, ActorInfo, ActivationInfo, OnGameplayAbilityEndedDelegate, TriggerEventData);
}

void URPGGameplayAbility::ActivateAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo, const FGameplayEventData* TriggerEventData)
{
	const uint64 ActivationSerial = ++RPGActivationSerial;
	bIsEndingRPGAbility = false;
	bAllowEndingTargetResolution = false;
	bDidStartActivation = false;
	NotificationReceivedSpecIndices.Reset();
	ActionApproachTask = nullptr;
	bApproachAttempted = false;
	ActionTargetingPhase.Reset();
	ActionTarget.Reset();
	bContactAttempted = false;
	bActionTargetFromPlayerView = false;
	ActionSource.Reset();
	ActionController.Reset();
	bHasRequestedActionTarget = false;
	bRequestedNoExternalTarget = false;
	if (TriggerEventData)
	{
		auto* Envelope = const_cast<UAbilityActivationTargetContext*>(Cast<UAbilityActivationTargetContext>(TriggerEventData->OptionalObject));
		if (Envelope)
		{
			if (Envelope->bConsumed || Envelope->Spec != Handle || Envelope->Avatar != ActorInfo->AvatarActor
				|| Envelope->GetOuter() != ActorInfo->AbilitySystemComponent.Get()
				|| Envelope->ActorInfoGeneration != CastChecked<URPGAbilitySystemComponent>(ActorInfo->AbilitySystemComponent.Get())->GetActorInfoGeneration())
			{
				EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
				return;
			}
			Envelope->bConsumed = true;
			ActionActorInfoGeneration = Envelope->ActorInfoGeneration;
			bHasRequestedActionTarget = true;
			bRequestedNoExternalTarget = Envelope->Target.Mode == EAbilityTargetMode::NoExternalTarget;
			ActionTarget = Envelope->Target.Actor;
			ActionSource = GetAvatarBaseCharacter();
			ActionController = ActionSource.IsValid() ? ActionSource->GetController() : nullptr;
			ActionDirection = ActionSource.IsValid() ? ActionSource->GetActorForwardVector() : FVector::ForwardVector;
		}
	}
	if (bHasRequestedActionTarget || (AbilityAsset && AbilityAsset->GetTargetingProfile()))
	{
		const bool bTargetReady = bHasRequestedActionTarget ? IsActionTargetCurrent() : AcquireActionTarget();
		if (!IsActive() || RPGActivationSerial != ActivationSerial) { return; }
		if (!bTargetReady)
		{
			EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
			return;
		}
	}

	const bool bCommitted = AbilityCostSpec.CostPolicy != ECostPolicy::OnActivation || CommitAbility(Handle, ActorInfo, ActivationInfo);
	// Commit callbacks may synchronously end this activation.
	if (!IsActive() || RPGActivationSerial != ActivationSerial)
	{
		return;
	}
	if (!bCommitted)
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}
	if ((bHasRequestedActionTarget || (AbilityAsset && AbilityAsset->GetTargetingProfile())) && !IsActionTargetCurrent())
	{
		EndAbility(Handle, ActorInfo, ActivationInfo, true, true);
		return;
	}

	bDidStartActivation = true;

	if (!bCanMoveWhileCasting)
	{
		if (ABaseCharacter* Character = Cast<ABaseCharacter>(ActorInfo->AvatarActor.Get()))
		{
			CastingMovementComponent = Cast<URPGCharacterMovementComponent>(Character->GetCharacterMovement());
			if (URPGCharacterMovementComponent* Movement = CastingMovementComponent.Get())
			{
				Movement->AcquireCastingMovementLock(this, CastingMovementLockHandle);
			}
		}
	}

	// Lock acquisition changes movement mode and can synchronously invoke Blueprint end logic.
	if (!IsActive() || RPGActivationSerial != ActivationSerial)
	{
		return;
	}

	UAbilityTask_WaitGameplayEvent* WaitStartTask = UAbilityTask_WaitGameplayEvent::WaitGameplayEvent(
		this,
		Ability_TriggerEffect_Start,
		nullptr,
		false, // OnlyTriggerOnce
		true // OnlyMatchExact
	);

	if (WaitStartTask)
	{
		WaitStartTask->EventReceived.AddDynamic(this, &URPGGameplayAbility::OnStartEventReceived);
		WaitStartTask->ReadyForActivation();
	}

	UAbilityTask_WaitGameplayEvent* WaitEndTask = UAbilityTask_WaitGameplayEvent::WaitGameplayEvent(
		this,
		Ability_TriggerEffect_End,
		nullptr,
		false, // OnlyTriggerOnce
		true // OnlyMatchExact
	);
	
	if (WaitEndTask)
	{
		WaitEndTask->EventReceived.AddDynamic(this, &URPGGameplayAbility::OnEndEventReceived);
		WaitEndTask->ReadyForActivation();
	}

	Super::ActivateAbility(Handle, ActorInfo, ActivationInfo, TriggerEventData);

	if (IsActive() && RPGActivationSerial == ActivationSerial)
	{
		StartResolveTargets(EEffectApplyPolicy::ByActivation);
	}
}

void URPGGameplayAbility::EndAbility(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo,
	const FGameplayAbilityActivationInfo ActivationInfo, bool bReplicateEndAbility, bool bWasCancelled)
{
	if (bIsEndingRPGAbility || !IsEndAbilityValid(Handle, ActorInfo))
	{
		return;
	}

	// Let GAS defer the entire override while it holds an ability scope lock.
	if (ScopeLockCount > 0)
	{
		Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
		return;
	}

	TGuardValue<bool> EndingGuard(bIsEndingRPGAbility, true);
	StopActionTargetApproach();
	StopActionTargetContact();
	if (ActionAimTask) { ActionAimTask->EndTask(); ActionAimTask = nullptr; }
	if (GetName().Contains(TEXT("GA_Death")))
	{
		UE_LOG(LogTemp, Display, TEXT("[DEBUG-DEATH-20261015] DeathEnd Owner=%s Ability=%s Cancelled=%d NotifyReceived=%d"),
			*GetNameSafe(ActorInfo ? ActorInfo->AvatarActor.Get() : nullptr), *GetName(), bWasCancelled,
			NotificationReceivedSpecIndices.Contains(0));
	}
	StopAllTargetResolvers();

	// Existing end policies may produce synchronous results, but cannot leave
	// a hit window or asynchronous resolution running after GAS has ended.
	{
		TGuardValue<bool> EndResolutionGuard(bAllowEndingTargetResolution, true);
		if (bDidStartActivation)
		{
			for (int32 Index = 0; Index < EffectSpecs.Num(); ++Index)
			{
				const FAbilityEffectSpec& Spec = EffectSpecs[Index];
				if (Spec.ApplyPolicy == EEffectApplyPolicy::ByNotification && Spec.bIfNotificationMissed
					&& Spec.TargetResolver && !NotificationReceivedSpecIndices.Contains(Index))
				{
					NotificationReceivedSpecIndices.Add(Index);
					UE_LOG(LogTemp, Display,
						TEXT("%s: missing effect Notify for spec %d (%s); applying fallback on ability end."),
						*GetName(), Index, *Spec.EffectTag.ToString());
					StartResolveTargetsForSpec(Index);
				}
			}
		}
		if (bDidStartActivation || !AbilityAsset || !AbilityAsset->GetTargetingProfile())
		{
			StartResolveTargets(EEffectApplyPolicy::BeforeEndAbility);
		}
	}

	StopAllTargetResolvers();
	bDidStartActivation = false;
	NotificationReceivedSpecIndices.Reset();
	ActionTarget.Reset();
	bContactAttempted = false;
	bActionTargetFromPlayerView = false;
	ActionSource.Reset();
	ActionController.Reset();

	// Clear local ownership before release can re-enter gameplay through a movement callback.
	const FGuid ReleasedHandle = CastingMovementLockHandle;
	URPGCharacterMovementComponent* Movement = CastingMovementComponent.Get();
	CastingMovementLockHandle.Invalidate();
	CastingMovementComponent.Reset();
	if (Movement)
	{
		Movement->ReleaseCastingMovementLock(this, ReleasedHandle);
	}

	const FGuid FinishedDeathRequest = DeathPresentationRequestId;
	const TWeakObjectPtr<UCombatComponent> FinishedDeathSource = DeathPresentationSource;
	DeathPresentationRequestId.Invalidate();
	DeathPresentationSource.Reset();
	Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);
	if (UCombatComponent* Combat = FinishedDeathSource.Get())
	{
		Combat->FinishDeathPresentation(FinishedDeathRequest, false);
	}
	// End callbacks may already have reactivated the same per-actor instance.
	if (!IsActive()) { ActivationInputTag = FGameplayTag(); }
}

const FGameplayTagContainer* URPGGameplayAbility::GetCooldownTags() const
{
	FGameplayTagContainer* CooldownTags = const_cast<FGameplayTagContainer*>(Super::GetCooldownTags());
	if (!CooldownTags)
	{
		return nullptr;
	}

	CooldownTags->AppendTags(AbilityCostSpec.CooldownTags);

	return CooldownTags;
}

void URPGGameplayAbility::ApplyCooldown(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo) const
{
	UGameplayEffect* CooldownEffect = GetCooldownGameplayEffect();
	if (CooldownEffect)
	{
		FGameplayEffectSpec* NewSpec = new FGameplayEffectSpec(CooldownEffect, MakeEffectContext(Handle, ActorInfo), GetAbilityLevel(Handle, ActorInfo));
		FGameplayEffectSpecHandle SpecHandle(NewSpec);

		if (SpecHandle.IsValid())
		{
			const float Duration = AbilityCostSpec.CooldownDuration.GetValueAtLevel(GetAbilityLevel(Handle, ActorInfo));
			if (Duration <= 0.f)
			{
				// If duration is zero or negative, do not apply cooldown
				return;
			}

			SpecHandle.Data.Get()->SetSetByCallerMagnitude(
				Ability_Cooldown,
				Duration
			);
			
			// Apply the cooldown effect to the owner
			ApplyGameplayEffectSpecToOwner(Handle, ActorInfo, ActivationInfo, SpecHandle);
		}
	}
}

UGameplayEffect* URPGGameplayAbility::GetCooldownGameplayEffect() const
{
	if (!CooldownGameplayEffect)
	{
		UClass* EffectClass = CooldownGameplayEffectClass;
		if (!EffectClass)
		{
			EffectClass = UGameplayEffect::StaticClass();
		}

		CooldownGameplayEffect = NewObject<UGameplayEffect>(
			GetTransientPackage(),
			EffectClass,
			NAME_None,
			EObjectFlags::RF_Transactional
		);

		// Set duration policy to "HasDuration"
		CooldownGameplayEffect->DurationPolicy = EGameplayEffectDurationType::HasDuration;

		// Set set by caller
		FSetByCallerFloat SetByCallerFloat;
		SetByCallerFloat.DataTag = Ability_Cooldown;
		CooldownGameplayEffect->DurationMagnitude = FGameplayEffectModifierMagnitude(SetByCallerFloat);
	}

	return CooldownGameplayEffect;
}

bool URPGGameplayAbility::CheckCost(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, FGameplayTagContainer* OptionalRelevantTags) const
{
	UGameplayEffect* CostGE = GetCostGameplayEffect();
	if (CostGE)
	{
		// Apply cost entries
		ApplyCostEntries(ActorInfo->AbilitySystemComponent.Get(), CostGE, GetAbilityLevel(Handle, ActorInfo));

		UAbilitySystemComponent* AbilitySystemComponent = ActorInfo ? ActorInfo->AbilitySystemComponent.Get() : nullptr;
		if (ensure(AbilitySystemComponent))
		{
			if (!AbilitySystemComponent->CanApplyAttributeModifiers(CostGE, GetAbilityLevel(Handle, ActorInfo), MakeEffectContext(Handle, ActorInfo)))
			{
				const FGameplayTag& CostTag = UAbilitySystemGlobals::Get().ActivateFailCostTag;

				if (OptionalRelevantTags && CostTag.IsValid())
				{
					OptionalRelevantTags->AddTag(CostTag);
				}

				return false;
			}
		}
	}

	return true;
}

void URPGGameplayAbility::ApplyCost(const FGameplayAbilitySpecHandle Handle, const FGameplayAbilityActorInfo* ActorInfo, const FGameplayAbilityActivationInfo ActivationInfo) const
{
	UGameplayEffect* CostGE = GetCostGameplayEffect();
	if (CostGE)
	{
		ActorInfo->AbilitySystemComponent->ApplyGameplayEffectToSelf(
			CostGE,
			GetAbilityLevel(Handle, ActorInfo),
			MakeEffectContext(Handle, ActorInfo)
		);
	}
}

UGameplayEffect* URPGGameplayAbility::GetCostGameplayEffect() const
{
	if (!CostGameplayEffect)
	{
		UClass* EffectClass = CostGameplayEffectClass;
		if (!EffectClass)
		{
			EffectClass = UGameplayEffect::StaticClass();
		}

		CostGameplayEffect = NewObject<UGameplayEffect>(
			GetTransientPackage(),
			EffectClass,
			NAME_None,
			EObjectFlags::RF_Transactional
		);
	}

	return CostGameplayEffect;
}

void URPGGameplayAbility::ApplyCostEntries(UAbilitySystemComponent* ASC, UGameplayEffect* CostEffect, float Level) const
{
	if (bHasApplyCostEntries)
	{
		return;
	}

	if (!CostEffect || !ASC)
	{
		return;
	}
	
	for (const FAbilityCostEntry& CostEntry : AbilityCostSpec.CostEntries)
	{
		float CostValue = CostEntry.Magnitude.GetValueAtLevel(Level);
		float CurrentValue = ASC->GetNumericAttribute(CostEntry.Attribute);

		switch (CostEntry.CalcType)
		{
			case EMagnitudeCalcType::Flat:
				// CostValue is already flat, do nothing
				break;

			case EMagnitudeCalcType::PercentOfMax:
			{
				float MaxValue = 0.0f;
				URPGAttributeSet::HasMaxClampAttribute(
					ASC,
					CostEntry.Attribute,
					MaxValue
				);

				CostValue = MaxValue * CostValue; // max * percentage
				break;
			}

			case EMagnitudeCalcType::PercentOfCurrent:
			{
				CostValue = CurrentValue * CostValue; // current * percentage
				break;
			}
		}

		FGameplayModifierInfo ModifierInfo;
		ModifierInfo.Attribute = CostEntry.Attribute;

		if (CostEntry.bCanEndure && CostValue == CurrentValue)
		{
			ModifierInfo.ModifierOp = EGameplayModOp::Override;
			ModifierInfo.ModifierMagnitude = FGameplayEffectModifierMagnitude(1.0f);
		}
		else
		{
			ModifierInfo.ModifierOp = EGameplayModOp::Additive;
			ModifierInfo.ModifierMagnitude = FGameplayEffectModifierMagnitude(-CostValue);
		}
		                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                                           
		CostEffect->Modifiers.Add(ModifierInfo);
	}

	bHasApplyCostEntries = true;
}

void URPGGameplayAbility::ApplyEffectToTarget(int32 EffectSpecIndex, FAbilityEffectSpec& EffectSpec, const FGameplayAbilityTargetDataHandle& TargetDataHandle) const
{
	if (!EffectSpec.EffectClass)
	{
		return;
	}

	UAbilitySystemComponent* SourceASC = GetAbilitySystemComponentFromActorInfo();
	if (!SourceASC)
	{
		return;
	}
	
	FGameplayEffectContextHandle ContextHandle = MakeEffectContext(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo());

	ContextHandle.AddSourceObject(AbilityAsset);

	FGameplayEffectSpecHandle SpecHandle = SourceASC->MakeOutgoingSpec(
		EffectSpec.EffectClass,
		GetAbilityLevel(),
		ContextHandle
	);

	if (!SpecHandle.IsValid() || !SpecHandle.Data.IsValid())
	{
		return;
	}

	FGameplayEffectSpec* Spec = SpecHandle.Data.Get();

	Spec->SetSetByCallerMagnitude(
		Ability_Data_EffectSpecIndex,
		static_cast<float>(EffectSpecIndex)
	);

	ApplyGameplayEffectSpecToTarget(
		GetCurrentAbilitySpecHandle(),
		GetCurrentActorInfo(),
		GetCurrentActivationInfo(),
		SpecHandle,
		TargetDataHandle
	);
}

void URPGGameplayAbility::StartResolveTargets(EEffectApplyPolicy ApplyPolicy, const FGameplayTag* EffectTagPtr)
{
	const FGameplayTag EffectTag =
		ApplyPolicy == EEffectApplyPolicy::ByNotification && EffectTagPtr ? *EffectTagPtr : FGameplayTag();

	for (int32 Index = 0; Index < EffectSpecs.Num(); ++Index)
	{
		const FAbilityEffectSpec& Spec = EffectSpecs[Index];
		if (Spec.ApplyPolicy != ApplyPolicy || Spec.EffectTag != EffectTag || !Spec.TargetResolver)
		{
			continue;
		}

		if (ApplyPolicy == EEffectApplyPolicy::ByNotification && Spec.bIfNotificationMissed)
		{
			if (NotificationReceivedSpecIndices.Contains(Index))
			{
				continue;
			}
			NotificationReceivedSpecIndices.Add(Index);
		}

		StartResolveTargetsForSpec(Index);
	}
}

void URPGGameplayAbility::StartResolveTargetsForSpec(int32 EffectSpecIndex)
{
	if (!IsActive() || (bIsEndingRPGAbility && !bAllowEndingTargetResolution)
		|| !CurrentActorInfo || !EffectSpecs.IsValidIndex(EffectSpecIndex))
	{
		return;
	}

	UAbilityTargetResolver* Resolver = EffectSpecs[EffectSpecIndex].TargetResolver;
	if (!Resolver)
	{
		return;
	}

	// Restart a repeated Notify window without retaining its previous work.
	StopResolveTargets(Resolver);
	if (!IsActive() || (bIsEndingRPGAbility && !bAllowEndingTargetResolution))
	{
		return;
	}

	Resolver->OnTargetResolved.AddUniqueDynamic(this, &URPGGameplayAbility::OnTargetResolved);
	WindowHitActors.Remove(Resolver);
	ActiveTargetResolvers.Add(Resolver);
	Resolver->StartResolveTargets(CurrentActorInfo->AvatarActor.Get());
}

void URPGGameplayAbility::StopResolveTargets(UAbilityTargetResolver* Resolver)
{
	if (!Resolver || ActiveTargetResolvers.Remove(Resolver) == 0)
	{
		return;
	}

	// End hooks may emit results or end GAS recursively. Disconnect first.
	WindowHitActors.Remove(Resolver);
	Resolver->OnTargetResolved.RemoveDynamic(this, &URPGGameplayAbility::OnTargetResolved);
	Resolver->EndResolveTargets();
}

void URPGGameplayAbility::StopAllTargetResolvers()
{
	const TArray<TObjectPtr<UAbilityTargetResolver>> Resolvers = ActiveTargetResolvers.Array();
	ActiveTargetResolvers.Reset();
	WindowHitActors.Reset();
	for (UAbilityTargetResolver* Resolver : Resolvers)
	{
		if (Resolver) { Resolver->OnTargetResolved.RemoveDynamic(this, &URPGGameplayAbility::OnTargetResolved); }
	}
	for (UAbilityTargetResolver* Resolver : Resolvers)
	{
		if (Resolver) { Resolver->EndResolveTargets(); }
	}
}

void URPGGameplayAbility::OnStartEventReceived(FGameplayEventData Payload)
{
	if (!IsActive() || bIsEndingRPGAbility) { return; }

	FGameplayTag EffectTag;

	if (const UAnimNotifyState_TriggerEffect* NotifyState = Cast<UAnimNotifyState_TriggerEffect>(Payload.OptionalObject))
	{
		EffectTag = NotifyState->EffectTag;
	}
	else if (const UAnimNotify_TriggerEffect* Notify = Cast<UAnimNotify_TriggerEffect>(Payload.OptionalObject))
	{
		EffectTag = Notify->EffectTag;
	}
	
	if (!EffectTag.IsValid())
	{
		return;
	}
	StopActionTargetAim();
	StopActionTargetApproach();

	if (ActionContactTask) { ActionContactTask->ObserveHitWindow(const_cast<UObject*>(Payload.OptionalObject.Get())); }
	StartResolveTargets(EEffectApplyPolicy::ByNotification, &EffectTag);
}

void URPGGameplayAbility::OnEndEventReceived(FGameplayEventData Payload)
{
	if (!IsActive() || bIsEndingRPGAbility) { return; }

	if (const UAnimNotifyState_TriggerEffect* NotifyState = Cast<UAnimNotifyState_TriggerEffect>(Payload.OptionalObject))
	{
		const FGameplayTag& FormulaTag = NotifyState->EffectTag;

		for (FAbilityEffectSpec& Spec : EffectSpecs)
		{
			if (FormulaTag == Spec.EffectTag && Spec.TargetResolver)
			{
				if (ActionContactTask) { ActionContactTask->EndHitWindow(const_cast<UObject*>(Payload.OptionalObject.Get())); }
				StopResolveTargets(Spec.TargetResolver);
			}
		}
	}
}

void URPGGameplayAbility::OnTargetResolved(UAbilityTargetResolver* Resolver, const FGameplayAbilityTargetDataHandle& TargetDataHandle)
{
	if (!Resolver || !IsActive() || !ActiveTargetResolvers.Contains(Resolver)
		|| (bIsEndingRPGAbility && !bAllowEndingTargetResolution))
	{
		return;
	}

	FGameplayAbilityTargetDataHandle NewTargetDataHandle;
	TArray<AActor*> TargetActors = UAbilitySystemBlueprintLibrary::GetAllActorsFromTargetData(TargetDataHandle);

	for (AActor* TargetActor : TargetActors)
	{
		if (AbilityAsset && AbilityAsset->GetTargetingProfile())
		{
			if (!IsValid(TargetActor) || TargetActor->IsActorBeingDestroyed() || !ActionSource.IsValid()
				|| TargetActor->GetWorld() != ActionSource->GetWorld()) { continue; }
			if (!UE::IronicRPG::Combat::IsActorAvailable(TargetActor))
			{
				// Acquisition excludes Dying actors; actual hits respect their explicit reaction window.
				const UCombatComponent* Combat = TargetActor->FindComponentByClass<UCombatComponent>();
				if (!Combat || !Combat->CanReceivePostDeathHitReaction()) { continue; }
			}
			if (AbilityAsset->GetbRestrictHitsToActionTarget() && TargetActor != ActionTarget.Get()) { continue; }
			const UCombatTargetingProfile* Profile = AbilityAsset->GetTargetingProfile();
			const IRPGTeamAgentInterface* Team = Cast<IRPGTeamAgentInterface>(ActionSource.Get());
			const IRPGTeamAgentInterface* OtherTeam = Cast<IRPGTeamAgentInterface>(TargetActor);
			if (Profile->Relation != ECombatTargetRelation::Any)
			{
				const ETeamAttitude::Type Relation = Profile->Relation == ECombatTargetRelation::Hostile ? ETeamAttitude::Hostile : ETeamAttitude::Friendly;
				if (!Team || !OtherTeam || !Team->GetTeamTag().IsValid() || !OtherTeam->GetTeamTag().IsValid()
					|| Team->GetTeamAttitudeTowards(static_cast<const AActor*>(TargetActor)) != Relation) { continue; }
			}
		}
		if (UAbilitySystemComponent* TargetASC = UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(TargetActor))
		{
			if (AbilityAsset && AbilityAsset->GetTargetingProfile())
			{
				const UCombatTargetingProfile* Profile = AbilityAsset->GetTargetingProfile();
				if (!TargetASC->HasAllMatchingGameplayTags(Profile->RequiredTags) || TargetASC->HasAnyMatchingGameplayTags(Profile->BlockedTags)) { continue; }
			}
			if (TargetASC->HasAllMatchingGameplayTags(TargetRequiredTags) && !TargetASC->HasAnyMatchingGameplayTags(TargetBlockedTags))
			{
				if (AbilityAsset && AbilityAsset->GetTargetingProfile())
				{
					auto& Hits = WindowHitActors.FindOrAdd(Resolver);
					if (Hits.Contains(TargetActor)) { continue; }
					Hits.Add(TargetActor);
				}
				NewTargetDataHandle.Append(UAbilitySystemBlueprintLibrary::AbilityTargetDataFromActor(TargetActor));
			}
		}
	}

	if (AbilityAsset && AbilityAsset->GetTargetingProfile() && NewTargetDataHandle.Num() == 0) { return; }
	for (int32 i = 0; i < EffectSpecs.Num(); ++i)
	{
		FAbilityEffectSpec& EffectSpec = EffectSpecs[i];
		if (Resolver == EffectSpec.TargetResolver)
		{
			ApplyEffectToTarget(i, EffectSpec, NewTargetDataHandle);

			break;
		}
	}
}

