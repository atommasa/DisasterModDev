// Copyright Ironic Studio. All Rights Reserved.
#include "Items/ItemFragment.h"
#include "Characters/Attributes/RPGAttributeSet.h"

void UItemFragment_Attributes::PostLoad()
{
	Super::PostLoad();
	if (ModifierFormulas.IsEmpty())
	{
		for (const auto& Legacy : Modifiers)
		{
			auto& Entry = ModifierFormulas.AddDefaulted_GetRef();
			Entry.ModifiedAttribute = Legacy.Attribute;
			Entry.Formula.BaseBonus = Legacy.Magnitude;
		}
		Modifiers.Reset();
	}
}

bool UItemFragment_Attributes::ValidateModifiers(FString& OutError) const
{
	OutError.Reset();
	if (!Modifiers.IsEmpty()) { OutError = TEXT("Legacy modifiers must be promoted before editing formulas."); return false; }
	auto IsValidAttribute = [](const FGameplayAttribute& Attribute)
	{
		const UClass* Class = Attribute.IsValid() ? Attribute.GetAttributeSetClass() : nullptr;
		return Class && Class->IsChildOf(URPGAttributeSet::StaticClass()) &&
			FGameplayAttribute::IsGameplayAttributeDataProperty(Attribute.GetUProperty()) &&
			!Class->GetDefaultObject<URPGAttributeSet>()->GetMaxClampAttribute(Attribute).IsValid();
	};
	TSet<FGameplayAttribute> Seen;
	for (const auto& Modifier : ModifierFormulas)
	{
		if (!IsValidAttribute(Modifier.ModifiedAttribute) || Seen.Contains(Modifier.ModifiedAttribute) ||
			Modifier.ModifierOp != EGameplayModOp::Additive)
		{
			OutError = TEXT("Equipment requires unique RPG attributes, additive operations, and no current-resource attributes.");
			return false;
		}
		Seen.Add(Modifier.ModifiedAttribute);
		if (!FMath::IsFinite(Modifier.Formula.BaseBonus) || !FMath::IsFinite(Modifier.Formula.BaseCoefficient.GetValueAtLevel(1.f)))
		{
			OutError = TEXT("Equipment formula constants must be finite at level 1."); return false;
		}
		for (const auto& Term : Modifier.Formula.Terms)
		{
			if (!IsValidAttribute(Term.Attribute) ||
				(Term.Provider != EAttributeProvider::Source && Term.Provider != EAttributeProvider::Target) ||
				!FMath::IsFinite(Term.FlatBonus) || !FMath::IsFinite(Term.Coefficient.GetValueAtLevel(1.f)))
			{
				OutError = TEXT("Equipment terms require finite coefficients and intrinsic non-resource RPG attributes."); return false;
			}
		}
	}
	return true;
}
