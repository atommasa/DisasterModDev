// Copyright Ironic Studio. All Rights Reserved.

#pragma once

#include "Characters/Attributes/RPGAttributeSet.h"
#include "PartyAttributeSet.generated.h"

/** Shared resources for the currently controlled party. */
UCLASS()
class DISASTERMODDEV_API UPartyAttributeSet : public URPGAttributeSet
{
	GENERATED_BODY()

public:
	virtual const FGameplayAttribute GetMaxClampAttribute(const FGameplayAttribute& Attribute) const override;

public:
	UPROPERTY(BlueprintReadOnly, Category = "Attributes|Party")
	FGameplayAttributeData Prelude = 0.0f;
	ATTRIBUTE_ACCESSORS(UPartyAttributeSet, Prelude);

	UPROPERTY(BlueprintReadOnly, Category = "Attributes|Party")
	FGameplayAttributeData MaxPrelude = 100.0f;
	ATTRIBUTE_ACCESSORS(UPartyAttributeSet, MaxPrelude);

protected:
	virtual void PreAttributeBaseChange(const FGameplayAttribute& Attribute, float& NewValue) const override;
	virtual void PreAttributeChange(const FGameplayAttribute& Attribute, float& NewValue) override;
	virtual void PostAttributeChange(const FGameplayAttribute& Attribute, float OldValue, float NewValue) override;
};
