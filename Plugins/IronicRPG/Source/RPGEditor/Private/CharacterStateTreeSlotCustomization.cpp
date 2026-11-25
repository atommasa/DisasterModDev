// Copyright Ironic Studio. All Rights Reserved.
#include "CharacterStateTreeSlotCustomization.h"
#include "Characters/CharacterStateTreeConfig.h"
#include "StateTree.h"
#include "PropertyHandle.h"
#include "IPropertyUtilities.h"
#include "DetailWidgetRow.h"
#include "IDetailChildrenBuilder.h"
#include "IDetailPropertyRow.h"
#include "Widgets/Text/STextBlock.h"

TSharedRef<IPropertyTypeCustomization> FCharacterStateTreeConfigCustomization::MakeInstance()
{ return MakeShared<FCharacterStateTreeConfigCustomization>(); }
TSharedRef<IPropertyTypeCustomization> FCharacterStateTreeSlotCustomization::MakeInstance()
{ return MakeShared<FCharacterStateTreeSlotCustomization>(); }
void FCharacterStateTreeConfigCustomization::CustomizeHeader(
	TSharedRef<IPropertyHandle> Handle, FDetailWidgetRow& Row, IPropertyTypeCustomizationUtils& Utils)
{ Row.NameContent()[Handle->CreatePropertyNameWidget()]; }
void FCharacterStateTreeConfigCustomization::CustomizeChildren(
	TSharedRef<IPropertyHandle> Handle, IDetailChildrenBuilder& Builder, IPropertyTypeCustomizationUtils& Utils)
{
	const bool bMultiple = Handle->GetNumPerObjectValues() > 1;
	bool bAdded = false;
	if (!GIsTransacting && !bMultiple)
	{
		Handle->EnumerateRawData([&bAdded](void* Raw, int32, int32)
		{
			auto& Config = *static_cast<FCharacterStateTreeConfig*>(Raw);
			Config.Root.StateTree.LoadSynchronous();
			for (auto& Item : Config.LinkedOverrides)
			{
				if (Item.Mode == EStateTreeSlotMode::Replace) { Item.Reference.StateTree.LoadSynchronous(); }
				Item.SlotLabel = TEXT("Inactive / unknown slot: ") + Item.StateTag.ToString();
			}
			TArray<FCharacterStateTreeSlotDescription> Slots;
			FString Error;
			Config.GetSlotDescriptions(Slots, Error);
			for (const auto& Slot : Slots)
			{
				auto* Item = Config.LinkedOverrides.FindByPredicate([&](const auto& Value) { return Value.StateTag == Slot.StateTag; });
				if (!Item)
				{
					bAdded = true;
					Item = &Config.LinkedOverrides.AddDefaulted_GetRef();
					Item->StateTag = Slot.StateTag; Item->Mode = EStateTreeSlotMode::Inherit;
				}
				Item->bSlotRequired = Slot.Requirement == EStateTreeSlotRequirement::Required;
				Item->bSlotCanOverride = Slot.bCanOverride;
				Item->SlotDefaultAsset = Slot.DefaultAsset;
				Item->SlotLabel = Slot.StatePath + (Item->bSlotRequired ? TEXT(" [Required]") : TEXT(" [Optional]"));
			}
			return true;
		});
	}
	if (bAdded)
	{
		Handle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FCharacterStateTreeConfig, LinkedOverrides))->RequestRebuildChildren();
		if (Utils.GetPropertyUtilities()) { Utils.GetPropertyUtilities()->RequestForceRefresh(); }
	}
	Builder.AddProperty(Handle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FCharacterStateTreeConfig, Root)).ToSharedRef());
	Builder.AddProperty(Handle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FCharacterStateTreeConfig, LinkedOverrides)).ToSharedRef())
		.DisplayName(FText::FromString(TEXT("Behavior Slots"))).IsEnabled(!bMultiple);
}
void FCharacterStateTreeSlotCustomization::CustomizeHeader(
	TSharedRef<IPropertyHandle> Handle, FDetailWidgetRow& Row, IPropertyTypeCustomizationUtils& Utils)
{
	FString Label;
	Handle->EnumerateRawData([&](void* Raw, int32, int32)
	{
		const auto& Item = *static_cast<FRPGLinkedStateTreeOverride*>(Raw);
		Label = Item.SlotLabel.IsEmpty() ? Item.StateTag.ToString() : Item.SlotLabel;
		return true;
	});
	Row.NameContent()[SNew(STextBlock).Text(FText::FromString(Label))];
}
void FCharacterStateTreeSlotCustomization::CustomizeChildren(
	TSharedRef<IPropertyHandle> Handle, IDetailChildrenBuilder& Builder, IPropertyTypeCustomizationUtils& Utils)
{
	auto Tag = Handle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FRPGLinkedStateTreeOverride, StateTag));
	bool bManaged = false;
	Handle->EnumerateRawData([&](void* Raw, int32, int32)
	{
		const auto& Item = *static_cast<FRPGLinkedStateTreeOverride*>(Raw);
		bManaged = !Item.SlotLabel.IsEmpty() && !Item.SlotLabel.StartsWith(TEXT("Inactive /")); return true;
	});
	Builder.AddProperty(Tag.ToSharedRef()).IsEnabled(!bManaged);
	auto Mode = Handle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FRPGLinkedStateTreeOverride, Mode));
	bool bRequired = true, bCanOverride = true;
	uint8 CurrentMode = 0;
	Handle->EnumerateRawData([&](void* Raw, int32, int32)
	{
		bRequired = static_cast<FRPGLinkedStateTreeOverride*>(Raw)->bSlotRequired;
		bCanOverride = static_cast<FRPGLinkedStateTreeOverride*>(Raw)->bSlotCanOverride; return true;
	});
	if (!bCanOverride) { Mode->SetInstanceMetaData(TEXT("InvalidEnumValues"), TEXT("Disabled,Replace")); }
	else if (bRequired) { Mode->SetInstanceMetaData(TEXT("InvalidEnumValues"), TEXT("Disabled")); }
	Builder.AddProperty(Mode.ToSharedRef());
	Mode->GetValue(CurrentMode);
	const TWeakPtr<IPropertyUtilities> Utilities = Utils.GetPropertyUtilities();
	const TWeakPtr<IPropertyHandle> WeakHandle = Handle;
	Mode->SetOnPropertyValueChanged(FSimpleDelegate::CreateLambda([Utilities, WeakHandle]()
	{
		if (auto Strong = WeakHandle.Pin())
		{
			Strong->EnumerateRawData([](void* Raw, int32, int32)
			{
				auto& Item = *static_cast<FRPGLinkedStateTreeOverride*>(Raw);
				if (Item.Mode == EStateTreeSlotMode::Replace && Item.Reference.StateTree.IsNull())
				{ Item.Reference.StateTree = Item.SlotDefaultAsset; }
				return true;
			});
		}
		if (auto Strong = Utilities.Pin()) { Strong->RequestForceRefresh(); }
	}));
	if (static_cast<EStateTreeSlotMode>(CurrentMode) == EStateTreeSlotMode::Replace)
	{
		Builder.AddProperty(Handle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FRPGLinkedStateTreeOverride, Reference)).ToSharedRef());
	}
	else if (static_cast<EStateTreeSlotMode>(CurrentMode) == EStateTreeSlotMode::Inherit)
	{
		FString Default;
		Handle->EnumerateRawData([&](void* Raw, int32, int32)
		{ Default = static_cast<FRPGLinkedStateTreeOverride*>(Raw)->SlotDefaultAsset.ToString(); return true; });
		Builder.AddCustomRow(FText::FromString(TEXT("Inherited Asset")))
		.WholeRowContent()[SNew(STextBlock).Text(FText::FromString(Default.IsEmpty() ? TEXT("No default asset") : Default))];
	}
}
