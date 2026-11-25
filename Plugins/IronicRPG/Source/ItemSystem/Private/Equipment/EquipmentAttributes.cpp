// Copyright Ironic Studio. All Rights Reserved.
#include "Equipment/EquipmentComponent.h"
#include "Characters/BaseCharacter.h"
#include "Characters/Attributes/RPGAttributeSet.h"
#include "Characters/Components/CharacterAbilitySystemComponent.h"
#include "Assets/RPGAssetLibrary.h"
#include "UObject/StrongObjectPtr.h"
#include "Engine/World.h"
#include "TimerManager.h"

namespace EquipmentAttributes
{
	struct FResourceBefore
	{
		FGameplayAttribute Attribute;
		FGameplayAttribute Limit;
		float Maximum;
	};

	static TArray<FResourceBefore> CaptureResources(const UAbilitySystemComponent* ASC)
	{
		TArray<FResourceBefore> Result;
		if (!ASC) { return Result; }
		for (const UAttributeSet* Set : ASC->GetSpawnedAttributes())
		{
			const auto* RPGSet = Cast<URPGAttributeSet>(Set);
			if (!RPGSet) { continue; }
			for (TFieldIterator<FProperty> It(Set->GetClass()); It; ++It)
			{
				if (!FGameplayAttribute::IsGameplayAttributeDataProperty(*It)) { continue; }
				const FGameplayAttribute Resource(*It);
				if (!RPGSet->IsResourceAttribute(Resource)) { continue; }
				const FGameplayAttribute Limit = RPGSet->GetMaxClampAttribute(Resource);
				if (Limit.IsValid() && ASC->HasAttributeSetForAttribute(Limit))
				{
					Result.Add({ Resource, Limit, ASC->GetNumericAttribute(Limit) });
				}
			}
		}
		return Result;
	}

	static TArray<FItemAttributeModifier> GetModifiers(const UItemAsset* Item, const UAbilitySystemComponent* ASC)
	{
		const auto* Fragment = Item ? Cast<UItemFragment_Attributes>(Item->FindFragmentByClass(UItemFragment_Attributes::StaticClass())) : nullptr;
		TArray<FItemAttributeModifier> Result;
		if (!Fragment) { return Result; }
		for (const auto& Formula : Fragment->ModifierFormulas)
		{
			FItemAttributeModifier Entry;
			Entry.Attribute = Formula.ModifiedAttribute;
			Entry.Magnitude = RPGFormula::Evaluate(Formula.Formula, 1.f,
				[ASC](EAttributeProvider, const FGameplayAttribute& Attribute, float& Value)
				{
					Value = ASC->GetNumericAttributeBase(Attribute);
					return true;
				});
			if (Entry.Magnitude != 0.f) { Result.Add(Entry); }
		}
		return Result;
	}
}

bool UEquipmentComponent::ValidateItemAttributes(const UItemAsset* Item, FString& OutError) const
{
	OutError.Reset();
	const auto* Fragment = Item ? Cast<UItemFragment_Attributes>(Item->FindFragmentByClass(UItemFragment_Attributes::StaticClass())) : nullptr;
	if (!Fragment) { return true; }
	if (!Fragment->ValidateModifiers(OutError)) { return false; }
	const UAbilitySystemComponent* ASC = Character.IsValid() ? Character->AbilitySystemComponent.Get() : nullptr;
	for (const auto& Modifier : Fragment->ModifierFormulas)
	{
		if (!ASC || !ASC->HasAttributeSetForAttribute(Modifier.ModifiedAttribute))
		{
			OutError = TEXT("Character is missing an attribute set required by this equipment.");
			return false;
		}
		for (const auto& Term : Modifier.Formula.Terms)
		{
			if (!ASC->HasAttributeSetForAttribute(Term.Attribute))
			{
				OutError = TEXT("Character is missing an attribute set required by an equipment formula input."); return false;
			}
		}
	}
	for (const auto& Entry : EquipmentAttributes::GetModifiers(Item, ASC))
	{
		if (!FMath::IsFinite(Entry.Magnitude)) { OutError = TEXT("Equipment formula result is not finite."); return false; }
	}
	return true;
}

void UEquipmentComponent::ClearAttributeEffects()
{
	UAbilitySystemComponent* ASC = EffectOwner.Get();
	TGuardValue<bool> ApplyingGuard(bApplyingEffects, true);
	// Detach ownership before GAS notifications can reenter EndPlay or invalidation.
	const auto Retired = MoveTemp(AttributeEffects);
	AttributeEffects.Reset();
	EffectOwner.Reset();
	FRPGAttributeRestoreScope RestoreGuard(ASC);
	if (ASC)
	{
		for (const auto& Pair : Retired) { ASC->RemoveActiveGameplayEffect(Pair.Value.Handle); }
	}
}

bool UEquipmentComponent::UpdateAttributeEffects(const FEquipmentSaveData& Data, FString& OutError)
{
	OutError.Reset();
	UAbilitySystemComponent* ASC = Character.IsValid() ? Character->AbilitySystemComponent.Get() : nullptr;
	if (!ASC) { OutError = TEXT("Equipment requires a character ability system."); return false; }
	TGuardValue<bool> ApplyingGuard(bApplyingEffects, true);
	const uint64 Revision = PresentationRevision;
	FRPGAttributeRestoreScope RestoreGuard(ASC);
	if (EffectOwner.IsValid() && EffectOwner.Get() != ASC) { ClearAttributeEffects(); }
	const auto Resources = EquipmentAttributes::CaptureResources(ASC);
	TMap<FGameplayTag, FEquippedAttributeEffect> Next;
	TArray<TStrongObjectPtr<UGameplayEffect>> PendingDefinitions;
	TArray<FActiveGameplayEffectHandle> PendingHandles;
	auto DiscardPending = [&]()
	{
		for (const auto Handle : PendingHandles) { ASC->RemoveActiveGameplayEffect(Handle); }
		if (bEnded && Character.IsValid() && !Character->HasCharacterEndedPlay())
		{
			Character->TryFinishAttributeResourceRestoration();
		}
	};
	for (const auto& Pair : Data.Slots)
	{
		const UItemAsset* Item = URPGAssetLibrary::GetRPGAsset<UItemAsset>(Pair.Value);
		if (!ValidateItemAttributes(Item, OutError)) { break; }
		const auto Modifiers = EquipmentAttributes::GetModifiers(Item, ASC);
		if (Modifiers.IsEmpty()) { continue; }
		const auto* Existing = AttributeEffects.Find(Pair.Key);
		if (Existing && Existing->ItemId == Pair.Value && Existing->Modifiers == Modifiers && ASC->GetActiveGameplayEffect(Existing->Handle))
		{
			Next.Add(Pair.Key, *Existing);
			continue;
		}
		// Configure a private immutable definition before creating the spec; never mutate a GE asset or CDO.
		UGameplayEffect* Effect = NewObject<UGameplayEffect>(this, NAME_None, RF_Transient);
		PendingDefinitions.Emplace(Effect);
		Effect->DurationPolicy = EGameplayEffectDurationType::Infinite;
		// Native UGameplayEffect defaults to non-stacking; its setter is editor-only in UE 5.8.
		for (const auto& Modifier : Modifiers)
		{
			FGameplayModifierInfo& Entry = Effect->Modifiers.AddDefaulted_GetRef();
			Entry.Attribute = Modifier.Attribute;
			Entry.ModifierOp = EGameplayModOp::Additive;
			Entry.ModifierMagnitude = FScalableFloat(Modifier.Magnitude);
		}
		FGameplayEffectContextHandle Context = ASC->MakeEffectContext();
		Context.AddSourceObject(this);
		const auto Handle = ASC->ApplyGameplayEffectSpecToSelf(FGameplayEffectSpec(Effect, Context, 1.f));
		if (!Handle.IsValid()) { OutError = TEXT("Equipment attribute effect was rejected."); break; }
		PendingHandles.Add(Handle);
		if (bEnded || Revision != PresentationRevision || !Character.IsValid() || Character->HasCharacterEndedPlay())
		{
			OutError = TEXT("Equipment context changed during attribute application.");
			break;
		}
		FEquippedAttributeEffect Entry;
		Entry.ItemId = Pair.Value;
		Entry.Modifiers = Modifiers;
		Entry.Definition = Effect;
		Entry.Handle = Handle;
		Next.Add(Pair.Key, MoveTemp(Entry));
	}
	if (!OutError.IsEmpty())
	{
		DiscardPending();
		return false;
	}
	TArray<FActiveGameplayEffectHandle> Retired;
	for (const auto& Pair : AttributeEffects)
	{
		const auto* Replacement = Next.Find(Pair.Key);
		if (!Replacement || Replacement->Handle != Pair.Value.Handle) { Retired.Add(Pair.Value.Handle); }
	}
	for (const auto Handle : Retired) { ASC->RemoveActiveGameplayEffect(Handle); }
	if (bEnded || Revision != PresentationRevision || !Character.IsValid() || Character->HasCharacterEndedPlay())
	{
		DiscardPending();
		OutError = TEXT("Equipment context changed during attribute replacement.");
		return false;
	}
	AttributeEffects = MoveTemp(Next);
	EffectOwner = ASC;
	if (!FinishResourceRestoration.IsBound() || Character->NeedsInitialResourceScaling())
	{
		// Ordinary equipment changes preserve the existing proportional-resource policy exactly once, using final limits.
		for (const auto& Resource : Resources)
		{
			const float Maximum = ASC->GetNumericAttribute(Resource.Limit);
			if (Resource.Maximum > 0.f && Maximum != Resource.Maximum)
			{
				const float Current = ASC->GetNumericAttribute(Resource.Attribute);
				const float Base = ASC->GetNumericAttributeBase(Resource.Attribute);
				ASC->SetNumericAttributeBase(Resource.Attribute, Base + Current * (Maximum / Resource.Maximum - 1.f));
			}
		}
		URPGAttributeSet::ClampRestoredResources(ASC);
	}
	if (bEnded || Revision != PresentationRevision || !Character.IsValid() || Character->HasCharacterEndedPlay())
	{
		OutError = TEXT("Equipment context changed during resource adjustment."); return false;
	}
	Character->CompleteInitialResourceScaling();
	return true;
}

void UEquipmentComponent::UnbindFormulaInputs()
{
	if (GetWorld()) { GetWorld()->GetTimerManager().ClearTimer(FormulaRefreshTimer); }
	for (const auto& Set : FormulaInputSets)
	{
		if (Set.IsValid()) { Set->OnAttributeBaseChanged.RemoveAll(this); }
	}
	FormulaInputSets.Reset();
	FormulaInputs.Reset();
}

void UEquipmentComponent::BindFormulaInputs(const FEquipmentSaveData& Data)
{
	const bool bRefreshPending = FormulaRefreshTimer.IsValid();
	UnbindFormulaInputs();
	for (const auto& Pair : Data.Slots)
	{
		const auto* Item = URPGAssetLibrary::GetRPGAsset<UItemAsset>(Pair.Value);
		const auto* Fragment = Item ? Cast<UItemFragment_Attributes>(Item->FindFragmentByClass(UItemFragment_Attributes::StaticClass())) : nullptr;
		if (!Fragment) { continue; }
		for (const auto& Formula : Fragment->ModifierFormulas)
		{
			for (const auto& Term : Formula.Formula.Terms) { FormulaInputs.Add(Term.Attribute); }
		}
	}
	if (FormulaInputs.IsEmpty() || !Character.IsValid()) { return; }
	for (UAttributeSet* Set : Character->AbilitySystemComponent->GetSpawnedAttributes())
	{
		if (auto* RPGSet = Cast<URPGAttributeSet>(Set))
		{
			RPGSet->OnAttributeBaseChanged.AddUObject(this, &UEquipmentComponent::HandleFormulaInputChanged);
			FormulaInputSets.Add(RPGSet);
		}
	}
	if (bRefreshPending) { HandleFormulaInputChanged(*FormulaInputs.CreateConstIterator()); }
}

void UEquipmentComponent::HandleFormulaInputChanged(const FGameplayAttribute& Attribute)
{
	if (bEnded || !FormulaInputs.Contains(Attribute) || !GetWorld() || FormulaRefreshTimer.IsValid()) { return; }
	// Recompute after GAS has finished its base/current notification transaction.
	FormulaRefreshTimer = GetWorld()->GetTimerManager().SetTimerForNextTick(FTimerDelegate::CreateWeakLambda(this, [this]()
	{
		FormulaRefreshTimer.Invalidate();
		RefreshEquipment();
	}));
}
