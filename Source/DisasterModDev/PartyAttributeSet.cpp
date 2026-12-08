// Copyright Ironic Studio. All Rights Reserved.

#include "PartyAttributeSet.h"

const FGameplayAttribute UPartyAttributeSet::GetMaxClampAttribute(const FGameplayAttribute& Attribute) const
{
	return Attribute == GetPreludeAttribute() ? GetMaxPreludeAttribute() : FGameplayAttribute();
}

void UPartyAttributeSet::PreAttributeBaseChange(const FGameplayAttribute& Attribute, float& NewValue) const
{
	Super::PreAttributeBaseChange(Attribute, NewValue);

	if (Attribute == GetPreludeAttribute())
	{
		NewValue = FMath::Clamp(NewValue, 0.0f, MaxPrelude.GetBaseValue());
	}
	else if (Attribute == GetMaxPreludeAttribute())
	{
		NewValue = FMath::Max(NewValue, 0.0f);
	}
}

void UPartyAttributeSet::PreAttributeChange(const FGameplayAttribute& Attribute, float& NewValue)
{
	Super::PreAttributeChange(Attribute, NewValue);

	if (Attribute == GetPreludeAttribute())
	{
		NewValue = FMath::Clamp(NewValue, 0.0f, GetMaxPrelude());
	}
	else if (Attribute == GetMaxPreludeAttribute())
	{
		NewValue = FMath::Max(NewValue, 0.0f);
	}
}

void UPartyAttributeSet::PostAttributeChange(const FGameplayAttribute& Attribute, float OldValue, float NewValue)
{
	Super::PostAttributeChange(Attribute, OldValue, NewValue);

	if (Attribute == GetMaxPreludeAttribute() && (OldValue != NewValue || Prelude.GetBaseValue() > MaxPrelude.GetBaseValue()))
	{
		// Re-evaluate the resource with the new cap while preserving its base under temporary max modifiers.
		SetPrelude(Prelude.GetBaseValue());
	}
}
