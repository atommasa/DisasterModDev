// Copyright Ironic Studio. All Rights Reserved.


#include "Items/ItemAsset.h"
#include "Settings/EquipmentSettings.h"
#if WITH_EDITOR
#include "Misc/DataValidation.h"
#endif

UItemFragment* UItemAsset::FindFragmentByClass(TSubclassOf<UItemFragment> FragmentClass) const
{
	if (!FragmentClass) { return nullptr; }
	for (UItemFragment* Fragment : Fragments)
	{
		if (Fragment && Fragment->IsA(FragmentClass)) { return Fragment; }
	}
	return nullptr;
}

bool UItemAsset::MatchesEquipmentSlot(const FEquipmentSlotDefinition& Slot) const
{
	const auto* Equippable = Cast<UItemFragment_Equippable>(FindFragmentByClass(UItemFragment_Equippable::StaticClass()));
	if (!Equippable || !Equippable->AllowedSlots.HasTagExact(Slot.Slot)) { return false; }
	if (Slot.RequiredItemTags.IsEmpty()) { return true; }

	return Slot.TagMatchMode == EEquipmentTagMatchMode::Any
		? Equippable->EquipmentTags.HasAny(Slot.RequiredItemTags)
		: Equippable->EquipmentTags.HasAll(Slot.RequiredItemTags);
}

bool UItemAsset::ValidateDefinition(FString& Diagnostic) const
{
	Diagnostic.Reset();
	for (int32 Index = 0; Index < Fragments.Num(); ++Index)
	{
		const UItemFragment* Fragment = Fragments[Index];
		if (!IsValid(Fragment)) { Diagnostic = TEXT("Item contains an empty fragment."); return false; }
		for (int32 Other = 0; Other < Index; ++Other)
		{
			const UItemFragment* Previous = Fragments[Other];
			if (Fragment->IsA(Previous->GetClass()) || Previous->IsA(Fragment->GetClass())
				|| (Fragment->IsA<UItemFragment_Use>() && Previous->IsA<UItemFragment_Use>())
				|| (Fragment->IsA<UItemFragment_Equippable>() && Previous->IsA<UItemFragment_Equippable>())
				|| (Fragment->IsA<UItemFragment_Attributes>() && Previous->IsA<UItemFragment_Attributes>())
				|| (Fragment->IsA<UItemFragment_WorldVisual>() && Previous->IsA<UItemFragment_WorldVisual>()))
			{
				Diagnostic = TEXT("Item has duplicate fragment providers."); return false;
			}
		}
		if (const UItemFragment_Use* Use = Cast<UItemFragment_Use>(Fragment))
		{
			if (!Use->ActionClass || Use->ActionClass->HasAnyClassFlags(CLASS_Abstract | CLASS_Deprecated))
			{
				Diagnostic = TEXT("Use fragment requires a concrete action class."); return false;
			}
		}
		if (const auto* Attributes = Cast<UItemFragment_Attributes>(Fragment))
		{
			if (!Attributes->ValidateModifiers(Diagnostic)) { return false; }
		}
		if (const UItemFragment_Equippable* Equipment = Cast<UItemFragment_Equippable>(Fragment))
		{
			if (!GetDefault<UEquipmentSettings>()->ValidateSlots(Diagnostic)) { return false; }
			if (Equipment->AllowedSlots.IsEmpty())
			{
				Diagnostic = TEXT("Equippable fragment requires at least one allowed slot.");
				return false;
			}
			for (FGameplayTag Slot : Equipment->AllowedSlots)
			{
				if (!GetDefault<UEquipmentSettings>()->IsSlotRegistered(Slot))
				{
					Diagnostic = TEXT("Equippable fragment references a slot not registered in Equipment Settings.");
					return false;
				}
			}
		}
	}
	return true;
}

#if WITH_EDITOR
EDataValidationResult UItemAsset::IsDataValid(FDataValidationContext& Context) const
{
	const EDataValidationResult Parent = Super::IsDataValid(Context);
	FString Diagnostic;
	if (!ValidateDefinition(Diagnostic))
	{
		Context.AddError(FText::FromString(Diagnostic));
		return EDataValidationResult::Invalid;
	}
	return Parent == EDataValidationResult::Invalid ? Parent : EDataValidationResult::Valid;
}
#endif

