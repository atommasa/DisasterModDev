// Copyright Ironic Studio. All Rights Reserved.


#include "Characters/Attributes/RPGAttributeSet.h"
#include "GameplayEffectExtension.h"

void URPGAttributeSet::MaxValueChanged(const FGameplayAttribute& CurrentAttribute, float OldMaxValue, float NewMaxValue)
{
    if (bIsInitializing || ResourceAdjustmentSuppression > 0)
    {
        return;
    }

    UAbilitySystemComponent* ASC = GetOwningAbilitySystemComponent();
    if (!ASC || OldMaxValue <= 0.0f)
    {
        return;
    }

    const float CurrentValue = ASC->GetNumericAttribute(CurrentAttribute);
    const float NewCurrentValue = CurrentValue * NewMaxValue / OldMaxValue;
    const float Delta = NewCurrentValue - CurrentValue;

    UE_LOG(LogTemp, Display,
        TEXT("[Before Apply] %s CurrentValue=%f OldMax=%f NewMax=%f NewCurrent=%f Delta=%f"),
        *CurrentAttribute.GetName(),
        CurrentValue,
        OldMaxValue,
        NewMaxValue,
        NewCurrentValue,
        Delta
    );

    ASC->ApplyModToAttributeUnsafe(
        CurrentAttribute,
        EGameplayModOp::Additive,
        Delta
    );

    const float AfterValue = ASC->GetNumericAttribute(CurrentAttribute);

    UE_LOG(LogTemp, Display,
        TEXT("[After Apply] %s AfterValue=%f"),
        *CurrentAttribute.GetName(),
        AfterValue
    );
}

void URPGAttributeSet::GetSaveableAttributes(TSet<FGameplayAttribute>& OutSet) const
{
    OutSet.Reset();

    for (TFieldIterator<FProperty> PropIt(GetClass(), EFieldIteratorFlags::IncludeSuper); PropIt; ++PropIt)
    {
        FProperty* Property = *PropIt;

        if (!Property->HasAnyPropertyFlags(CPF_SaveGame))
        {
            continue;
        }

        if (!FGameplayAttribute::IsGameplayAttributeDataProperty(Property))
        {
            continue;
        }

        OutSet.Add(FGameplayAttribute(Property));
    }
}

void URPGAttributeSet::SaveAttributesTo(FCharacterSaveData& OutSaveData) const
{
    TSet<FGameplayAttribute> Saveables;
    GetSaveableAttributes(Saveables);

    for (const FGameplayAttribute& Attribute : Saveables)
    {
        // Base values include permanent changes and resource consumption, but not active modifiers.
        if (const FGameplayAttributeData* AttributeData = Attribute.GetGameplayAttributeData(this))
        {
            OutSaveData.Attributes.Add(Attribute, AttributeData->GetBaseValue());
        }
    }
}

void URPGAttributeSet::LoadAttributesFrom(const FCharacterSaveData& InSaveData)
{
    TGuardValue<bool> InitializationGuard(bIsInitializing, true);
    UAbilitySystemComponent* ASC = Cast<AActor>(GetOuter()) ? GetOwningAbilitySystemComponent() : nullptr;

    TSet<FGameplayAttribute> Saveables;
    GetSaveableAttributes(Saveables);

    for (const FGameplayAttribute& Attribute : Saveables)
    {
        if (!Attribute.IsValid())
        {
            continue;
        }

        const float* SavedValuePtr = InSaveData.Attributes.Find(Attribute);
        if (!SavedValuePtr)
        {
            continue;
        }

        FGameplayAttributeData* AttributeData = Attribute.GetGameplayAttributeData(this);

        if (!AttributeData)
        {
            continue;
        }

        const float SavedValue = *SavedValuePtr;

        if (ASC && ASC->GetAttributeSet(Attribute.GetAttributeSetClass()) == this)
        {
            // Re-evaluate existing modifiers against the restored base instead of bypassing GAS aggregation.
            ASC->SetNumericAttributeBase(Attribute, SavedValue);
        }
        else
        {
            AttributeData->SetBaseValue(SavedValue);
            AttributeData->SetCurrentValue(SavedValue);
        }

        UE_LOG(LogTemp, Display,
            TEXT("[LoadAttributesFrom] %s Base=%f Current=%f"),
            *Attribute.GetName(),
            AttributeData->GetBaseValue(),
            AttributeData->GetCurrentValue()
        );
    }

}

bool URPGAttributeSet::HasMaxClampAttribute(const UAbilitySystemComponent* ASC, const FGameplayAttribute& Attribute, float& OutMaxValue)
{
    if (!ASC)
    {
		return false;
    }

	OutMaxValue = 0.0f;

    UClass* AttributeSetClass = Attribute.GetAttributeSetClass();

    const URPGAttributeSet* AttributeSet = Cast<URPGAttributeSet>(ASC->GetAttributeSet(AttributeSetClass));
    if (AttributeSet)
    {
        const FGameplayAttribute& MaxAttribute = GetMaxClampAttributeFor(Attribute);
        OutMaxValue = MaxAttribute.GetNumericValue(AttributeSet);
        return true;
    }

	return false;
}

FGameplayAttribute URPGAttributeSet::GetMaxClampAttributeFor(const FGameplayAttribute& Attribute)
{
    UClass* AttributeSetClass = Attribute.GetAttributeSetClass();
	return AttributeSetClass && AttributeSetClass->IsChildOf(URPGAttributeSet::StaticClass())
		? AttributeSetClass->GetDefaultObject<URPGAttributeSet>()->GetMaxClampAttribute(Attribute) : FGameplayAttribute();
}

FRPGAttributeRestoreScope::FRPGAttributeRestoreScope(UAbilitySystemComponent* ASC)
{
	if (!ASC) { return; }
	for (UAttributeSet* Set : ASC->GetSpawnedAttributes())
	{
		if (auto* RPGSet = Cast<URPGAttributeSet>(Set))
		{
			++RPGSet->ResourceAdjustmentSuppression;
			Sets.Add(RPGSet);
		}
	}
}

FRPGAttributeRestoreScope::~FRPGAttributeRestoreScope()
{
	for (const auto& Set : Sets) { if (Set.IsValid()) { --Set->ResourceAdjustmentSuppression; } }
}

void URPGAttributeSet::ClampRestoredResources(UAbilitySystemComponent* ASC)
{
	if (!ASC) { return; }
	FRPGAttributeRestoreScope Guard(ASC);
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
			if (!Limit.IsValid() || !ASC->HasAttributeSetForAttribute(Limit)) { continue; }
			const float Maximum = FMath::Max(0.f, ASC->GetNumericAttribute(Limit));
			const float Base = ASC->GetNumericAttributeBase(Resource);
			const float Clamped = FMath::Clamp(Base, 0.f, Maximum);
			if (Base != Clamped) { ASC->SetNumericAttributeBase(Resource, Clamped); }
		}
	}
}

void URPGAttributeSet::PostAttributeBaseChange(const FGameplayAttribute& Attribute, float OldValue, float NewValue) const
{
	Super::PostAttributeBaseChange(Attribute, OldValue, NewValue);
	if (OldValue != NewValue) { OnAttributeBaseChanged.Broadcast(Attribute); }
}
