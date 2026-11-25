// Copyright Ironic Studio. All Rights Reserved.


#include "RPGIdGraphPin.h"
#include "RPGIdBlueprintAssetType.h"
#include "SRPGIdAssetPicker.h"

#include "Assets/RPGPrimaryAsset.h"
#include "Assets/RPGAssetManager.h"

#include "DetailLayoutBuilder.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraph/EdGraphSchema.h"
#include "PropertyCustomizationHelpers.h"
#include "ScopedTransaction.h"

#include "K2Node_CallFunction.h"
#include "K2Node_FunctionEntry.h"
#include "K2Node_StructOperation.h"
#include "K2Node_Variable.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "RPGIdGraphPin"

TSharedPtr<SGraphPin> FRPGIdGraphPinFactory::CreatePin(UEdGraphPin* InPin) const
{
	if (!InPin)
	{
		return nullptr;
	}

	if (RPGIdBlueprintAssetType::IsSingleRPGId(InPin->PinType))
	{
		return SNew(SRPGIdGraphPin, InPin);
	}

	return nullptr;
}

void SRPGIdGraphPin::Construct(const FArguments& InArgs, UEdGraphPin* InGraphPinObj)
{
	IdPin = InGraphPinObj;
	SGraphPin::Construct(SGraphPin::FArguments(), InGraphPinObj);
}

TSharedRef<SWidget> SRPGIdGraphPin::GetDefaultValueWidget()
{
	const TSharedRef<SWidget> DefaultValue = CreatePropertyEntryBox();
	UK2Node_FunctionEntry* Entry = IdPin && bOnlyShowDefaultValue ? Cast<UK2Node_FunctionEntry>(IdPin->GetOwningNodeUnchecked()) : nullptr;
	if (!Entry || !Entry->IsEditable() || IdPin->Direction != EGPD_Output)
	{
		return DefaultValue;
	}

	return SNew(SVerticalBox)
		+ SVerticalBox::Slot().AutoHeight()
		[
			DefaultValue
		]
		+ SVerticalBox::Slot().AutoHeight().Padding(0, 3, 0, 0)
		[
			SNew(SHorizontalBox)
			+ SHorizontalBox::Slot().AutoWidth().VAlign(VAlign_Center).Padding(0, 0, 6, 0)
			[
				SNew(STextBlock).Font(IDetailLayoutBuilder::GetDetailFont()).Text(LOCTEXT("InputAssetType", "Asset Type"))
			]
			+ SHorizontalBox::Slot().FillWidth(1)
			[
				RPGIdBlueprintAssetType::CreateInputTypeSelector(*Entry, IdPin->PinName, GetDefaultValueIsEditable())
			]
		];
}

TSharedRef<SWidget> SRPGIdGraphPin::CreatePropertyEntryBox()
{
	return SNew(SBox)
		.Visibility_Lambda([WeakThis = TWeakPtr<SRPGIdGraphPin>(SharedThis(this))]()
			{
				const TSharedPtr<SRPGIdGraphPin> Widget = WeakThis.Pin();
				const UEdGraphPin* Pin = Widget ? Widget->IdPin : nullptr;
				return Pin && (!Pin->HasAnyConnections() || Pin->GetOwningNode()->IsA<UK2Node_FunctionEntry>())
					? EVisibility::Visible : EVisibility::Collapsed;
			})
		[
			SNew(SRPGIdAssetPicker)
			.LimitedType(this, &SRPGIdGraphPin::GetLimitedType)
			.ObjectPath(this, &SRPGIdGraphPin::GetObjectPath)
			.OnObjectChanged(this, &SRPGIdGraphPin::UpdatePinValue)
		];
}

FRPGId SRPGIdGraphPin::GetCurrentRPGId() const
{
	FRPGId Result;

	if (!GraphPinObj)
	{
		return Result;
	}

	const FString DefaultValue = GraphPinObj->GetDefaultAsString();

	if (!DefaultValue.IsEmpty())
	{
		FRPGId::StaticStruct()->ImportText(
			*DefaultValue,
			&Result,
			nullptr,
			PPF_None,
			nullptr,
			FRPGId::StaticStruct()->GetName()
		);
	}

	return Result;
}

void SRPGIdGraphPin::SetCurrentRPGId(const FRPGId& NewValue)
{
	if (!GraphPinObj)
	{
		return;
	}

	FString ExportedText;

	FRPGId::StaticStruct()->ExportText(
		ExportedText,
		&NewValue,
		nullptr,
		nullptr,
		PPF_None,
		nullptr
	);

	const FScopedTransaction Transaction(
		LOCTEXT("SetRPGIdPinValue", "Set RPG Id Pin Value")
	);

	GraphPinObj->Modify();

	if (const UEdGraphSchema* Schema = GraphPinObj->GetSchema())
	{
		Schema->TrySetDefaultValue(*GraphPinObj, ExportedText);
	}

}

void SRPGIdGraphPin::UpdatePinValue(const FAssetData& SelectedAsset)
{
	FRPGId NewValue = GetCurrentRPGId();

	if (SelectedAsset.IsValid())
	{
		const FPrimaryAssetId AssetId = SelectedAsset.GetPrimaryAssetId();

		if (AssetId.IsValid())
		{
			const FName LimitedType = GetLimitedType();
			if (!LimitedType.IsNone() && AssetId.PrimaryAssetType.GetName() != LimitedType)
			{
				return;
			}
			NewValue.Id = AssetId.PrimaryAssetName;
			SetCurrentRPGId(NewValue);
			return;
		}
	}

	NewValue.Id = ID_None;
	SetCurrentRPGId(NewValue);
}

FString SRPGIdGraphPin::GetObjectPath() const
{
	const FRPGId Id = GetCurrentRPGId();
	FAssetData AssetData;
	return Id.IsValid() && URPGAssetManager::Get().GetPrimaryAssetData(FPrimaryAssetId(Id.GetIdType(), Id.Id), AssetData)
		? AssetData.GetSoftObjectPath().ToString() : FString();
}

static FProperty* TryFindPropertyForPin(const UEdGraphPin* Pin)
{
	if (!Pin)
	{
		return nullptr;
	}

	const UEdGraphNode* Node = Pin->GetOwningNode();
	if (!Node)
	{
		return nullptr;
	}
	
	if (const UEdGraphPin* ParentPin = Pin->ParentPin)
	{
		FProperty* ParentProperty = TryFindPropertyForPin(ParentPin);
		if (ParentProperty)
		{
			if (FStructProperty* StructProperty = CastField<FStructProperty>(ParentProperty))
			{
				FString MemberName = Pin->PinName.ToString();
				if (MemberName.RemoveFromStart(ParentPin->PinName.ToString() + TEXT("_")))
				{
					return StructProperty->Struct->FindPropertyByName(FName(MemberName));
				}
			}
		}
		return nullptr;
	}

	if (const UK2Node_CallFunction* CallFunctionNode = Cast<UK2Node_CallFunction>(Node))
	{
		if (UFunction* Function = CallFunctionNode->GetTargetFunction())
		{
			return Function->FindPropertyByName(Pin->PinName);
		}
	}

	if (const UK2Node_StructOperation* Operation = Cast<UK2Node_StructOperation>(Node))
	{
		return Operation->StructType ? Operation->StructType->FindPropertyByName(Pin->PinName) : nullptr;
	}

	if (const UK2Node_Variable* VariableNode = Cast<UK2Node_Variable>(Node))
	{
		return VariableNode->GetPropertyForVariable();
	}

	return nullptr;
}

FName SRPGIdGraphPin::GetLimitedType() const
{
	const FProperty* Property = TryFindPropertyForPin(IdPin);
	if (Property && Property->HasMetaData(ID_TYPE_TAG))
	{
		return FName(Property->GetMetaData(ID_TYPE_TAG));
	}
	if (!IdPin)
	{
		return NAME_None;
	}
	const UEdGraphNode* Node = IdPin->GetOwningNode();
	if (const UK2Node_FunctionEntry* Entry = Cast<UK2Node_FunctionEntry>(Node))
	{
		return RPGIdBlueprintAssetType::GetInputType(*Entry, IdPin->PinName);
	}
	if (const UK2Node_CallFunction* Call = Cast<UK2Node_CallFunction>(Node))
	{
		if (!IdPin->ParentPin && IdPin->Direction == EGPD_Input)
		{
			if (const UFunction* Function = Call->GetTargetFunction())
			{
				return RPGIdBlueprintAssetType::GetInputType(*Function, IdPin->PinName);
			}
		}
	}
	return NAME_None;
}
