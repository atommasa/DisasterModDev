// Copyright Ironic Studio. All Rights Reserved.
#include "Abilities/AbilityDataTypes.h"
#include "Serialization/Archive.h"

void FAbilityData::PostSerialize(const FArchive& Ar)
{
	if (Ar.IsLoading())
	{
		// The legacy property is retained under its exact name so old tagged assets and save records still load.
		if (AbilityGrantType == EAbilitySavePolicy::Equippable)
		{
			bSaveToCharacterData = true;
		}
		else if (AbilityGrantType == EAbilitySavePolicy::NonSavable)
		{
			bSaveToCharacterData = false;
		}
		// Retire the legacy value so future saves cannot overwrite a newly authored persistence choice.
		AbilityGrantType = EAbilitySavePolicy::Default;
	}
}

float RPGFormula::Evaluate(const FAbilityFormula& Formula, float Level,
	TFunctionRef<bool(EAttributeProvider, const FGameplayAttribute&, float&)> ResolveAttribute)
{
	float Total = 0.f;
	for (const auto& Term : Formula.Terms)
	{
		float Value = 0.f;
		if (!Term.Attribute.IsValid() || !ResolveAttribute(Term.Provider, Term.Attribute, Value)) { continue; }
		Total += Value * Term.Coefficient.GetValueAtLevel(Level) + Term.FlatBonus;
	}
	return Total * Formula.BaseCoefficient.GetValueAtLevel(Level) + Formula.BaseBonus;
}
