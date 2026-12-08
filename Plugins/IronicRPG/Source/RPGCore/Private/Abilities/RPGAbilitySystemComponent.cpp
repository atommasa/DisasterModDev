// Copyright Ironic Studio. All Rights Reserved.


#include "Abilities/RPGAbilitySystemComponent.h"

#include "Characters/BaseCharacter.h"

#include "Abilities/RPGGameplayAbility.h"
#include "Abilities/AbilityAsset.h"
#include "Assets/RPGAssetLibrary.h"


URPGAbilitySystemComponent::URPGAbilitySystemComponent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	
}

bool URPGAbilitySystemComponent::CanEquipAbilityById(FRPGId AbilityId) const
{
	return GetAbilitySlotEligibility(AbilityId) == EAbilitySlotResult::Success;
}

EAbilitySlotResult URPGAbilitySystemComponent::GetAbilitySlotEligibility(FRPGId AbilityId) const
{
	FAbilityData Data;
	if (!FindAbilityDataById(AbilityId, Data)) { return EAbilitySlotResult::AbilityNotLearned; }
	if (!IsValid(Data.AbilityAsset)) { return EAbilitySlotResult::MissingAbilityAsset; }

	const ABaseCharacter* Character = Cast<ABaseCharacter>(GetAvatarActor());
	const FRPGId CharacterId = Character ? Character->GetId() : FRPGId();
	return Data.AbilityAsset->GetEquipSlotResult(CharacterId);
}

bool URPGAbilitySystemComponent::CanUseAbilityByAI(FRPGId AbilityId) const
{
	FAbilityData Data;
	return FindAbilityDataById(AbilityId, Data) && IsValid(Data.AbilityAsset) && Data.AbilityAsset->GetbCanBeUsedByAI();
}

bool URPGAbilitySystemComponent::FindAbilityDataById(FRPGId AbilityId, FAbilityData& OutAbilityData) const
{
	OutAbilityData = FAbilityData();
	if (!AbilityId.IsValid()) { return false; }
	const FAbilityData* Data = LearnedAbilities.Find(AbilityId);
	if (!Data || !FindAbilitySpecFromHandle(Data->AbilitySpecHandle)) { return false; }
	OutAbilityData = *Data;
	return true;
}

TArray<URPGGameplayAbility*> URPGAbilitySystemComponent::GetAbilityInstancesById(FRPGId AbilityId, bool bOnlyActive) const
{
	TArray<URPGGameplayAbility*> Result;
	FAbilityData Data;
	if (!FindAbilityDataById(AbilityId, Data)) { return Result; }
	const FGameplayAbilitySpec* Spec = FindAbilitySpecFromHandle(Data.AbilitySpecHandle);
	if (!Spec) { return Result; }
	for (UGameplayAbility* Instance : Spec->GetAbilityInstances())
	{
		URPGGameplayAbility* RPGAbility = Cast<URPGGameplayAbility>(Instance);
		if (IsValid(RPGAbility) && !RPGAbility->HasAnyFlags(RF_ClassDefaultObject) && (!bOnlyActive || RPGAbility->IsActive()))
		{
			Result.AddUnique(RPGAbility);
		}
	}
	return Result;
}

bool URPGAbilitySystemComponent::IsAbilityActiveById(FRPGId AbilityId) const
{
	FAbilityData Data;
	if (!FindAbilityDataById(AbilityId, Data)) { return false; }
	const FGameplayAbilitySpec* Spec = FindAbilitySpecFromHandle(Data.AbilitySpecHandle);
	return Spec && Spec->IsActive();
}
FGameplayTag URPGAbilitySystemComponent::ConsumeActivationInputTag(FGameplayAbilitySpecHandle Handle)
{
	if (PendingInputActivation.Spec != Handle) { return FGameplayTag(); }
	const FGameplayTag Result = PendingInputActivation.InputTag;
	PendingInputActivation = FInputActivationContext();
	return Result;
}



ABaseCharacter* URPGAbilitySystemComponent::GetBaseCharacterOwner() const
{
	return Cast<ABaseCharacter>(GetOwnerActor());
}

void URPGAbilitySystemComponent::LearnAbility(const FAbilityData& AbilityData)
{
	LearnAbility(AbilityData, [WeakThis = MakeWeakObjectPtr(this)](const FAbilityData& AbilityData)
		{
			if (WeakThis.IsValid())
			{
				WeakThis->OnLearnedAbilityDelegate.Broadcast(AbilityData);
			}
		});
}

void URPGAbilitySystemComponent::LearnAbility(const FAbilityData& AbilityData, TFunction<void(const FAbilityData&)> OnLearnedCallback)
{
	if (HasLearnedAbility(AbilityData.AbilityId))
	{
		UE_LOG(LogTemp, Display, TEXT("URPGAbilitySystemComponent::LearnAbility - Ability already learned: %s"), *AbilityData.AbilityId.ToString());
		return;
	}

	UE_LOG(LogTemp, Display, TEXT("URPGAbilitySystemComponent::LearnAbility - %s is learning ability: %s"),
		*GetNameSafe(GetOwnerActor()), *AbilityData.AbilityId.ToString());

	const uint32 Generation = AbilityLearnGeneration;
	// Asynchronously load the AbilityAsset
	TSharedPtr<FStreamableHandle> Handle = URPGAssetLibrary::LoadAssetByRPGIdAsync(AbilityData.AbilityId, { "Ability", "UI" },
		[WeakThis = MakeWeakObjectPtr(this), AbilityData, OnLearnedCallback, Generation](URPGPrimaryAsset* Asset)
		{
			if (!WeakThis.IsValid())
			{
				OnLearnedCallback(FAbilityData());
				return;
			}

			AActor* Owner = WeakThis->GetOwner();
			const ABaseCharacter* Character = Cast<ABaseCharacter>(Owner);
			if (WeakThis->AbilityLearnGeneration != Generation || !IsValid(Owner) || Owner->IsActorBeingDestroyed()
				|| (Character && Character->HasCharacterEndedPlay()))
			{
				return;
			}
			WeakThis->OnLearnedAbility(Cast<UAbilityAsset>(Asset), AbilityData);

			FAbilityData Learned;
			WeakThis->FindAbilityDataById(AbilityData.AbilityId, Learned);
			OnLearnedCallback(Learned);
		});
}

void URPGAbilitySystemComponent::LearnAbilities(const TArray<FAbilityData>& AbilitiesData)
{
	LearnAbilities(AbilitiesData, [WeakThis = MakeWeakObjectPtr(this)](const TArray<FAbilityData>& AbilitiesData)
		{
			if (WeakThis.IsValid())
			{
				WeakThis->OnLearnedAbilitiesDelegate.Broadcast(AbilitiesData);
			}
		});
}

void URPGAbilitySystemComponent::LearnAbilities(const TArray<FAbilityData>& AbilitiesData, TFunction<void(const TArray<FAbilityData>&)> OnLearnedCallback)
{
	TMap<FRPGId, FAbilityData> AbilitiesToLearn;
	for (const FAbilityData& AbilityData : AbilitiesData)
	{
		if (HasLearnedAbility(AbilityData.AbilityId))
		{
			UE_LOG(LogTemp, Display, TEXT("URPGAbilitySystemComponent::LearnAbilities - Ability already learned: %s"), *AbilityData.AbilityId.ToString());
			continue;
		}

		AbilitiesToLearn.Add(AbilityData.AbilityId, AbilityData);

		UE_LOG(LogTemp, Display, TEXT("URPGAbilitySystemComponent::LearnAbilities - %s is learning ability: %s"),
			*GetNameSafe(GetOwnerActor()), *AbilityData.AbilityId.ToString());
	}

	const uint32 Generation = AbilityLearnGeneration;
	TArray<FRPGId> AbilityIdsToLoad;
	AbilitiesToLearn.GetKeys(AbilityIdsToLoad);

	TSharedPtr<FStreamableHandle> Handle = URPGAssetLibrary::LoadAssetArrayByRPGIdsAsync(AbilityIdsToLoad, {"Ability", "UI"}, 
		[WeakThis = MakeWeakObjectPtr(this), AbilitiesToLearn, OnLearnedCallback, Generation](TArray<URPGPrimaryAsset*> Assets)
		{
			if (!WeakThis.IsValid())
			{
				OnLearnedCallback({ });
				return;
			}

			AActor* Owner = WeakThis->GetOwner();
			const ABaseCharacter* Character = Cast<ABaseCharacter>(Owner);
			if (WeakThis->AbilityLearnGeneration != Generation || !IsValid(Owner) || Owner->IsActorBeingDestroyed()
				|| (Character && Character->HasCharacterEndedPlay()))
			{
				return;
			}
			for (URPGPrimaryAsset* Asset : Assets)
			{
				if (!WeakThis.IsValid() || WeakThis->AbilityLearnGeneration != Generation || !IsValid(Owner) || Owner->IsActorBeingDestroyed()
					|| (Character && Character->HasCharacterEndedPlay()))
				{
					return;
				}
				WeakThis->OnLearnedAbility(Cast<UAbilityAsset>(Asset), AbilitiesToLearn[Asset->GetId()]);
			}

			TArray<FAbilityData> LearnedAbilitiesData;
			for (const auto& Pair : AbilitiesToLearn)
			{
				FAbilityData Learned;
				if (WeakThis->FindAbilityDataById(Pair.Key, Learned)) { LearnedAbilitiesData.Add(Learned); }
			}
			OnLearnedCallback(LearnedAbilitiesData);
		});
}

void URPGAbilitySystemComponent::UnlearnAbility(const FRPGId& AbilityId)
{
	if (!IsOwnerActorAuthoritative() || IsInnateAbilityById(AbilityId)) { return; }
	const FGameplayAbilitySpecHandle SpecHandle = LearnedAbilities.FindRef(AbilityId).AbilitySpecHandle;
	FGameplayAbilitySpec* Spec = FindAbilitySpecFromHandle(SpecHandle);
	for (auto It = EquippedAbilities.CreateIterator(); It; ++It)
	{
		if (It.Value() == AbilityId)
		{
			if (Spec) { Spec->GetDynamicSpecSourceTags().RemoveTag(It.Key()); }
			It.RemoveCurrent();
		}
	}
	if (SpecHandle.IsValid())
	{
		// Remove the ability from the ability system component
		ClearAbility(SpecHandle);

		// Remove from learned abilities list
		LearnedAbilities.Remove(AbilityId);

		// Remove from pending learned abilities list
		PendingLearnedAbilities.Remove(AbilityId);
	}
	else
	{
		UE_LOG(LogTemp, Display, TEXT("URPGAbilitySystemComponent::UnlearnAbility - Ability not found to unlearn: %s"), *AbilityId.ToString());
	}
}

bool URPGAbilitySystemComponent::IsInnateAbilityById(FRPGId AbilityId) const
{
	const ABaseCharacter* Character = GetBaseCharacterOwner();
	FAbilityData Definition;
	return Character && Character->FindInnateAbility(AbilityId, Definition);
}

bool URPGAbilitySystemComponent::SetAbilityLevelById(FRPGId AbilityId, int32 Level)
{
	if (!IsOwnerActorAuthoritative() || Level < 1 || IsInnateAbilityById(AbilityId)) { return false; }
	FAbilityData* Data = LearnedAbilities.Find(AbilityId);
	FGameplayAbilitySpec* Spec = Data ? FindAbilitySpecFromHandle(Data->AbilitySpecHandle) : nullptr;
	if (!Spec) { return false; }
	Data->Level = Level;
	Spec->Level = Level;
	MarkAbilitySpecDirty(*Spec);
	return true;
}

void URPGAbilitySystemComponent::UnlearnAllAbilities()
{
	if (!IsOwnerActorAuthoritative()) { return; }
	++AbilityLearnGeneration;
	TArray<FRPGId> Ids;
	LearnedAbilities.GetKeys(Ids);
	for (const FRPGId& Id : Ids) { UnlearnAbility(Id); }
	PendingLearnedAbilities.Empty();
}

void URPGAbilitySystemComponent::ResetAbilitiesForCharacterData()
{
	++AbilityLearnGeneration;
	ClearAllAbilities();
	LearnedAbilities.Empty();
	PendingLearnedAbilities.Empty();
	EquippedAbilities.Empty();
}

bool URPGAbilitySystemComponent::HasLearnedAbility(const FRPGId& AbilityId) const
{
	return LearnedAbilities.Contains(AbilityId);
}

bool URPGAbilitySystemComponent::HasLearnedAbilityWithTags(const FGameplayTagContainer& AbilityTags) const
{
	for (const FGameplayAbilitySpec& Spec : GetActivatableAbilities())
	{
		const UGameplayAbility* Ability = Spec.Ability;
		if (Ability && Ability->GetAssetTags().HasAny(AbilityTags))
		{
			return true;
		}
	}

	return false;
}

bool URPGAbilitySystemComponent::TryActivateAbilityById(FRPGId AbilityId, bool bAllowRemoteActivation)
{
	const FGameplayAbilitySpecHandle& SpecHandle = LearnedAbilities.FindRef(AbilityId).AbilitySpecHandle;
	if (SpecHandle.IsValid())
	{
		return TryActivateAbility(SpecHandle, bAllowRemoteActivation);
	}
	else
	{
		UE_LOG(LogTemp, Display, TEXT("URPGAbilitySystemComponent::TryActivateAbilityById - Ability not found to activate: %s"), *AbilityId.ToString());
		return false;
	}
}

void URPGAbilitySystemComponent::EquipAbilityById(FRPGId AbilityId, const FGameplayTag& InputTag)
{
	const EAbilitySlotResult Result = TryEquipAbilityById(AbilityId, InputTag);
	if (Result != EAbilitySlotResult::Success)
	{
		UE_LOG(LogTemp, Display, TEXT("EquipAbilityById rejected %s in %s: %s"),
			*AbilityId.ToString(), *InputTag.ToString(), *UEnum::GetValueAsString(Result));
	}
}

void URPGAbilitySystemComponent::UnequipAbilityByInputId(const FGameplayTag& InputTag)
{
	TryUnequipAbilityByInputId(InputTag);
}

EAbilitySlotResult URPGAbilitySystemComponent::TryEquipAbilityById(FRPGId AbilityId, const FGameplayTag& InputTag)
{
	if (!IsOwnerActorAuthoritative()) { return EAbilitySlotResult::NotAuthority; }
	if (!InputTag.IsValid()) { return EAbilitySlotResult::InvalidSlot; }
	const EAbilitySlotResult Eligibility = GetAbilitySlotEligibility(AbilityId);
	if (Eligibility != EAbilitySlotResult::Success) { return Eligibility; }

	UpdateAbilitySlot(InputTag, AbilityId);
	return EAbilitySlotResult::Success;
}

EAbilitySlotResult URPGAbilitySystemComponent::TryUnequipAbilityByInputId(const FGameplayTag& InputTag)
{
	if (!IsOwnerActorAuthoritative()) { return EAbilitySlotResult::NotAuthority; }
	if (!InputTag.IsValid()) { return EAbilitySlotResult::InvalidSlot; }
	UpdateAbilitySlot(InputTag, FRPGId());
	return EAbilitySlotResult::Success;
}

void URPGAbilitySystemComponent::UpdateAbilitySlot(const FGameplayTag& InputTag, FRPGId AbilityId)
{
	const FRPGId PreviousId = EquippedAbilities.FindRef(InputTag);
	if (PreviousId == AbilityId) { return; }

	ABILITYLIST_SCOPE_LOCK();
	FGameplayAbilitySpec* PreviousSpec = FindAbilitySpecFromHandle(LearnedAbilities.FindRef(PreviousId).AbilitySpecHandle);
	FGameplayAbilitySpec* NewSpec = FindAbilitySpecFromHandle(LearnedAbilities.FindRef(AbilityId).AbilitySpecHandle);
	if (PreviousSpec) { PreviousSpec->GetDynamicSpecSourceTags().RemoveTag(InputTag); }
	if (NewSpec) { NewSpec->GetDynamicSpecSourceTags().AddTag(InputTag); }
	if (AbilityId.IsValid()) { EquippedAbilities.Add(InputTag, AbilityId); }
	else { EquippedAbilities.Remove(InputTag); }

	// Notify after both Specs and the slot mapping agree. Existing presses retain their original Spec.
	if (PreviousSpec) { MarkAbilitySpecDirty(*PreviousSpec); }
	if (NewSpec) { MarkAbilitySpecDirty(*NewSpec); }
}

void URPGAbilitySystemComponent::OnLearnedAbility(UAbilityAsset* AbilityAsset, const FAbilityData& AbilityData)
{
	if (!IsOwnerActorAuthoritative())
	{
		return;
	}

	if (!AbilityAsset)
	{
		UE_LOG(LogTemp, Display, TEXT("URPGAbilitySystemComponent::LearnAbility - %s learned a null ability asset: %s"),
			*GetNameSafe(GetOwnerActor()), *AbilityData.AbilityId.ToString());
		return;
	}

	const ABaseCharacter* Character = GetBaseCharacterOwner();
	if (!AbilityAsset->AllowsLearningForCharacter(Character ? Character->GetId() : FRPGId()))
	{
		UE_LOG(LogTemp, Warning, TEXT("URPGAbilitySystemComponent::LearnAbility - Character not allowed to learn ability: %s"), *AbilityAsset->GetId().ToString());
		return;
	}

	TSoftClassPtr<URPGGameplayAbility> AbilityClass = AbilityAsset->GetAbilityClass();
	if (!AbilityClass.IsValid())
	{
		UE_LOG(LogTemp, Warning, TEXT("URPGAbilitySystemComponent::LearnAbility - Invalid AbilityClass in AbilityAsset: %s"), *AbilityAsset->GetId().ToString());
		return;
	}

	FAbilityData NewAbilityData = AbilityData;
	FAbilityData Innate;
	if (Character && Character->FindInnateAbility(AbilityData.AbilityId, Innate))
	{
		NewAbilityData.Level = Innate.Level;
		NewAbilityData.bSaveToCharacterData = false;
	}
	else { NewAbilityData.bSaveToCharacterData = true; }


	if (NewAbilityData.Level <= 0)
	{
		NewAbilityData.Level = 1;

		UE_LOG(LogTemp, Warning, TEXT("URPGAbilitySystemComponent::LearnAbility - Level must be greater than 0. Setting to 1."));
	}

	if (HasLearnedAbility(AbilityAsset->GetId()))
	{
		UE_LOG(LogTemp, Display, TEXT("URPGAbilitySystemComponent::LearnAbility - Ability already learned: %s"), *AbilityAsset->GetId().ToString());
		return;
	}

	NewAbilityData.AbilityAsset = AbilityAsset;

	FGameplayAbilitySpec AbilitySpec(
		AbilityClass.Get(),		// Ability class
		NewAbilityData.Level,	// Ability level
		INDEX_NONE,				// Input ID (not used here, can be set when equipping)
		AbilityAsset			// Source object
	);

	// Add the ability to the ability system component
	NewAbilityData.AbilitySpecHandle = GiveAbility(AbilitySpec);

	LearnedAbilities.Add(AbilityAsset->GetId(), NewAbilityData);

	PendingLearnedAbilities.Remove(AbilityAsset->GetId());

	OnLearnedAbilityDelegate.Broadcast(NewAbilityData);

	UE_LOG(LogTemp, Display, TEXT("URPGAbilitySystemComponent::LearnAbility - %s learned ability: %s at level %d"),
		*GetNameSafe(GetOwnerActor()), *AbilityAsset->GetId().ToString(), NewAbilityData.Level);
}

UGameplayAbility* URPGAbilitySystemComponent::CreateNewInstanceOfAbility(FGameplayAbilitySpec& Spec, const UGameplayAbility* Ability)
{
	UGameplayAbility* NewAbility = Super::CreateNewInstanceOfAbility(Spec, Ability);
	if (URPGGameplayAbility* RPGAbility = Cast<URPGGameplayAbility>(NewAbility))
	{
		RPGAbility->InitAbilityFrom(Cast<UAbilityAsset>(Spec.SourceObject));
	}

	return NewAbility;
}
