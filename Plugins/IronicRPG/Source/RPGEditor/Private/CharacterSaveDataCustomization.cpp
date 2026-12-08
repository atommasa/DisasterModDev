// Copyright Ironic Studio. All Rights Reserved.


#include "CharacterSaveDataCustomization.h"
#include "PropertyCustomizationHelpers.h"
#include "DetailWidgetRow.h"
#include "IDetailGroup.h"
#include "IDetailChildrenBuilder.h"
#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "IPropertyUtilities.h"
#include "ScopedTransaction.h"

#include "Widgets/SBoxPanel.h"
#include "Widgets/Images/SImage.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Input/SNumericEntryBox.h"
#include "Widgets/Text/STextBlock.h"

#include "RPGSettings.h"

#include "Characters/CharacterDataTypes.h"
#include "Characters/CharacterAsset.h"
#include "Assets/RPGAssetManager.h"
#include "Abilities/AbilityAsset.h"
#include "RPGEditor.h"

namespace
{
    float GetSavedAttributeValue(const FCharacterSaveData& SaveData, const FGameplayAttribute& Attribute)
    {
        if (const float* Value = SaveData.Attributes.Find(Attribute))
        {
            return *Value;
        }

        return Attribute.GetNumericValue(Attribute.GetAttributeSetClass()->GetDefaultObject<UAttributeSet>());
    }
}

void FCharacterSaveDataCustomization::CustomizeHeader(TSharedRef<IPropertyHandle> PropertyHandle, FDetailWidgetRow& HeaderRow, IPropertyTypeCustomizationUtils& CustomizationUtils)
{
    Handler = PropertyHandle;

    TArray<UObject*> OuterObjects;
    PropertyHandle->GetOuterObjects(OuterObjects);

    HeaderRow
        .NameContent()
        [
            PropertyHandle->CreatePropertyNameWidget()
        ]
        .ValueContent()
        .MinDesiredWidth(200.0f)
        .MaxDesiredWidth(400.0f)
        [
            PropertyHandle->CreatePropertyValueWidget()
		];
}

void FCharacterSaveDataCustomization::CustomizeChildren(TSharedRef<IPropertyHandle> PropertyHandle, IDetailChildrenBuilder& ChildBuilder, IPropertyTypeCustomizationUtils& CustomizationUtils)
{
	TArray<UObject*> CharacterOwners;
	PropertyHandle->GetOuterObjects(CharacterOwners);
	const bool bCharacterDefaults = PropertyHandle->GetProperty()->GetFName() == TEXT("DefaultData") && !CharacterOwners.IsEmpty()
		&& !CharacterOwners.ContainsByPredicate([](const UObject* Owner) { return !Owner || !Owner->IsA<UCharacterAsset>(); });
	if (bCharacterDefaults)
	{
		// Reparent the existing definition property without putting a definition reference into saved instance state.
		IDetailLayoutBuilder& Layout = ChildBuilder.GetParentCategory().GetParentLayout();
		const TSharedRef<IPropertyHandle> Mode = Layout.GetProperty(TEXT("ModelMode"), UCharacterAsset::StaticClass());
		ChildBuilder.AddProperty(Mode);
		const TSharedPtr<IPropertyUtilities> Utilities = CustomizationUtils.GetPropertyUtilities();
		Mode->SetOnPropertyValueChanged(FSimpleDelegate::CreateLambda([Utilities]() { if (Utilities) { Utilities->RequestForceRefresh(); } }));
		if (CastChecked<UCharacterAsset>(CharacterOwners[0])->GetModelMode() == ECharacterModelMode::Appearance)
		{
			ChildBuilder.AddProperty(Layout.GetProperty(TEXT("DefaultAppearanceId"), UCharacterAsset::StaticClass()));
		}
	}
    uint32 NumChildren;
    PropertyHandle->GetNumChildren(NumChildren);
    for (uint32 i = 0; i < NumChildren; ++i)
    {
        TSharedPtr<IPropertyHandle> ChildHandle = PropertyHandle->GetChildHandle(i);
        if (ChildHandle.IsValid())
        {
			if (bCharacterDefaults && ChildHandle->GetProperty()->GetFName() == GET_MEMBER_NAME_CHECKED(FCharacterSaveData, CharacterMesh))
			{
				if (CastChecked<UCharacterAsset>(CharacterOwners[0])->GetModelMode() == ECharacterModelMode::Appearance) { continue; }
			}
			if (ChildHandle->GetProperty()->GetFName() == GET_MEMBER_NAME_CHECKED(FCharacterSaveData, AppearanceId))
			{
				TArray<UObject*> Owners;
				PropertyHandle->GetOuterObjects(Owners);
				if (!Owners.IsEmpty() && Owners[0]->IsA<UCharacterAsset>()) { continue; }
			}
            if (ChildHandle->GetProperty()->GetFName() == GET_MEMBER_NAME_CHECKED(FCharacterSaveData, LearnedAbilities))
            {
				LearnedAbilitiesHandle = ChildHandle;
                TArray<UObject*> Owners;
                PropertyHandle->GetOuterObjects(Owners);
                if (!Owners.IsEmpty() && Owners[0]->IsA<UCharacterAsset>())
                {
                    ChildHandle->SetPropertyDisplayName(NSLOCTEXT("CharacterAbilities", "InitialLearned", "Initial Learned Abilities"));
                }
            }
            else if (ChildHandle->GetProperty()->GetFName() == GET_MEMBER_NAME_CHECKED(FCharacterSaveData, Attributes))
            {
				CostomizeEntryIdSection(ChildBuilder, ChildHandle.ToSharedRef());
                continue;
			}

            ChildBuilder.AddProperty(ChildHandle.ToSharedRef());
        }
    }
}

void FCharacterSaveDataCustomization::UpdateLearnedOptions()
{
    if (!LearnedAbilitiesHandle.IsValid() || !LearnedAbilitiesHandle->IsValidHandle())
    {
        return;
    }

    LearnedOptions.Reset();

    uint32 Num = 0;
    LearnedAbilitiesHandle->GetNumChildren(Num);
    
    for (uint32 i = 0; i < Num; ++i)
    {
        TSharedPtr<IPropertyHandle> AbilityDataHandle = LearnedAbilitiesHandle->GetChildHandle(i);
        if (!AbilityDataHandle.IsValid())
        {
            continue;
        }

        TSharedPtr<IPropertyHandle> AbilityIdHandle = AbilityDataHandle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FAbilityData, AbilityId));
        if (!AbilityIdHandle.IsValid())
        {
            continue;
        }

		FRPGId IdValue;
        void* ValuePtr = nullptr;
        if (AbilityIdHandle->GetValueData(ValuePtr) == FPropertyAccess::Success && ValuePtr)
        {
            IdValue = *static_cast<FRPGId*>(ValuePtr);
        }

		LearnedOptions.Add(MakeShared<FRPGId>(IdValue));
    }
}

void FCharacterSaveDataCustomization::CostomizeEntryIdSection(IDetailChildrenBuilder& ChildBuilder, TSharedRef<IPropertyHandle> ChildHandle)
{
    TArray<UClass*> Classes;
    GetDerivedClasses(URPGAttributeSet::StaticClass(), Classes);

    IDetailGroup& AttributesGroup = ChildBuilder.AddGroup(GET_MEMBER_NAME_CHECKED(FCharacterSaveData, Attributes), FText::FromString("Default Attributes"), true);

    for (UClass* Class : Classes)
    {
        IDetailGroup& Group = AttributesGroup.AddGroup(Class->GetFName(), FText::FromName(Class->GetFName()), true);

        if (URPGAttributeSet* AttributeSet = Class->GetDefaultObject<URPGAttributeSet>())
        {
            TSet<FGameplayAttribute> Saveables;
            AttributeSet->GetSaveableAttributes(Saveables);

            for (const FGameplayAttribute& Attribute : Saveables)
            {
                Group.AddWidgetRow()
                    .NameContent()
                    [
                        SNew(STextBlock)
                            .Text(FText::FromString(Attribute.AttributeName))
                    ]
                    .ValueContent()
                    [
                        GenerateAttributeEntryBox(Attribute, Saveables)
                    ];
            }
        }
    }
}

TSharedRef<SWidget> FCharacterSaveDataCustomization::GenerateAttributeEntryBox(const FGameplayAttribute& Attribute,
    const TSet<FGameplayAttribute>& SaveableAttributes)
{
    const FGameplayAttribute MaxAttribute = URPGAttributeSet::GetMaxClampAttributeFor(Attribute);
    TArray<FGameplayAttribute> ClampedAttributes;
    for (const FGameplayAttribute& Candidate : SaveableAttributes)
    {
        if (URPGAttributeSet::GetMaxClampAttributeFor(Candidate) == Attribute)
        {
            ClampedAttributes.Add(Candidate);
        }
    }

    const TSharedRef<bool> bValueEdited = MakeShared<bool>(false);
    const TSharedRef<SHorizontalBox> EntryBox = SNew(SHorizontalBox)
        + SHorizontalBox::Slot()
        .AutoWidth()
        .Padding(FMargin(5.0f, 2.0f, 2.0f, 2.0f))
        .HAlign(HAlign_Left)
        .VAlign(VAlign_Center)
        [
            SNew(SNumericEntryBox<float>)
                .MinDesiredValueWidth(50.0f)
                .Value_Lambda([this, Attribute]() -> TOptional<float> {
                    TArray<void*> RawData;
                    Handler->AccessRawData(RawData);
                    if (!RawData.IsEmpty())
                    {
                        if (FCharacterSaveData* SaveData = static_cast<FCharacterSaveData*>(RawData[0]))
                        {
                            if (const float* Found = SaveData->Attributes.Find(Attribute))
                            {
                                return *Found;
                            }
                            if (const URPGAttributeSet* AttributeSet = Attribute.GetAttributeSetClass()->GetDefaultObject<URPGAttributeSet>())
                            {
                                const float DefaultValue = Attribute.GetNumericValue(AttributeSet);
                                SaveData->Attributes.Add(Attribute, DefaultValue);
                                return DefaultValue;
                            }
                        }
                    }
                    return {};
                })
                .OnValueChanged_Lambda([bValueEdited](float) { *bValueEdited = true; })
                .OnValueCommitted_Lambda([this, Attribute, MaxAttribute, ClampedAttributes = MoveTemp(ClampedAttributes), bValueEdited]
                    (float NewValue, ETextCommit::Type CommitType) {
                    // Slate also commits when an untouched field loses focus.
                    const bool bEdited = *bValueEdited;
                    *bValueEdited = false;
                    if (CommitType == ETextCommit::OnCleared || (CommitType != ETextCommit::OnEnter && !bEdited))
                    {
                        return;
                    }

                    FScopedTransaction Transaction(NSLOCTEXT("CharacterSaveData", "EditAttribute", "Edit Attribute Value"));
                    Handler->NotifyPreChange();

                    TArray<void*> RawData;
                    Handler->AccessRawData(RawData);
                    for (void* DataPtr : RawData)
                    {
                        if (FCharacterSaveData* SaveData = static_cast<FCharacterSaveData*>(DataPtr))
                        {
                            SaveData->Attributes.Add(Attribute, NewValue);
                            if (MaxAttribute.IsValid() && NewValue > GetSavedAttributeValue(*SaveData, MaxAttribute))
                            {
                                SaveData->Attributes.Add(MaxAttribute, NewValue);
                            }
                            for (const FGameplayAttribute& ClampedAttribute : ClampedAttributes)
                            {
                                SaveData->Attributes.Add(ClampedAttribute, NewValue);
                            }
                        }
                    }

                    Handler->NotifyPostChange(EPropertyChangeType::ValueSet);
                })
        ];

    if (MaxAttribute.IsValid())
    {
        EntryBox->AddSlot()
        .AutoWidth()
        .Padding(FMargin(5.0f, 2.0f, 2.0f, 2.0f))
        .VAlign(VAlign_Center)
        [
            SNew(SButton)
                .ButtonStyle(FAppStyle::Get(), "NoBorder")
                .ToolTipText(NSLOCTEXT("CharacterSaveData", "SetToMaxValue", "Set to Maximum Value"))
                .ContentPadding(FMargin(2.0f, 0.0f))
                .OnClicked_Lambda([this, Attribute, MaxAttribute]() {
                    FScopedTransaction Transaction(NSLOCTEXT("CharacterSaveData", "SetAttributeToMaxValue", "Set Attribute to Maximum Value"));
                    Handler->NotifyPreChange();

                    TArray<void*> RawData;
                    Handler->AccessRawData(RawData);
                    for (void* DataPtr : RawData)
                    {
                        if (FCharacterSaveData* SaveData = static_cast<FCharacterSaveData*>(DataPtr))
                        {
                            const float CurrentMax = GetSavedAttributeValue(*SaveData, MaxAttribute);
                            SaveData->Attributes.Add(Attribute, CurrentMax);
                        }
                    }

                    Handler->NotifyPostChange(EPropertyChangeType::ValueSet);
                    return FReply::Handled();
                })
                [
                    SNew(SImage)
                        .Image(FRPGEditorStyleSet::Get().GetBrush("Icons.Maximize"))
                        .ColorAndOpacity(FColor::Silver)
                ]
        ];
    }

    return EntryBox;
}
