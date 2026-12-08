// Copyright Ironic Studio. All Rights Reserved.


#include "RPGIdGraphPin.h"
#include "RPGIdBlueprintAssetType.h"
#include "SRPGIdAssetPicker.h"

#include "Assets/LoadRPGAssetAsync.h"
#include "Assets/RPGPrimaryAsset.h"
#include "Assets/RPGAssetManager.h"

#include "DetailLayoutBuilder.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraph/EdGraphSchema.h"
#include "EdGraphSchema_K2.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "PropertyCustomizationHelpers.h"
#include "ScopedTransaction.h"
#include "Styling/AppStyle.h"

#include "K2Node_BaseAsyncTask.h"
#include "K2Node_CallFunction.h"
#include "K2Node_FunctionEntry.h"
#include "K2Node_StructOperation.h"
#include "K2Node_Variable.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/SBoxPanel.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "RPGIdGraphPin"

namespace
{
	bool IsRPGAsyncAssetClassPin(const UEdGraphPin& Pin)
	{
		if (Pin.Direction != EGPD_Input || Pin.PinName != TEXT("AssetClass") || Pin.PinType.IsContainer() ||
			Pin.PinType.PinCategory != UEdGraphSchema_K2::PC_Class || Pin.PinType.PinSubCategoryObject != URPGPrimaryAsset::StaticClass())
		{
			return false;
		}

		const auto* AsyncNode = Cast<UK2Node_BaseAsyncTask>(Pin.GetOwningNodeUnchecked());
		const UFunction* Factory = AsyncNode ? AsyncNode->GetFactoryFunction() : nullptr;
		if (!Factory) { return false; }

		return (Factory->GetOuterUClass() == ULoadRPGAssetAsync::StaticClass() &&
				Factory->GetFName() == GET_FUNCTION_NAME_CHECKED(ULoadRPGAssetAsync, LoadRPGAssetByIdAsync)) ||
			(Factory->GetOuterUClass() == ULoadRPGAssetsAsync::StaticClass() &&
				Factory->GetFName() == GET_FUNCTION_NAME_CHECKED(ULoadRPGAssetsAsync, LoadRPGAssetsByIdsAsync));
	}

	FText GetAssetClassLabel(const UClass* Class)
	{
		return Class ? Class->GetDisplayNameText() : LOCTEXT("NoAssetClass", "None");
	}
}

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

	if (IsRPGAsyncAssetClassPin(*InPin))
	{
		return SNew(SRPGAsyncAssetClassGraphPin, InPin);
	}

	return nullptr;
}

void SRPGAsyncAssetClassGraphPin::Construct(const FArguments& InArgs, UEdGraphPin* InGraphPinObj)
{
	SGraphPin::Construct(SGraphPin::FArguments(), InGraphPinObj);
}

TArray<UClass*> SRPGAsyncAssetClassGraphPin::GetAssetClassChoices()
{
	const URPGAssetManager& AssetManager = URPGAssetManager::Get();
	TArray<UClass*> Classes;
	for (const FName Type : AssetManager.GetAllAssetTypes())
	{
		UClass* Class = AssetManager.GetAssetTypeClass(Type);
		if (Class && Class->IsChildOf(URPGPrimaryAsset::StaticClass()))
		{
			Classes.AddUnique(Class);
		}
	}
	Classes.Sort([](const UClass& Left, const UClass& Right) { return Left.GetDisplayNameText().CompareTo(Right.GetDisplayNameText()) < 0; });
	return Classes;
}

TSharedRef<SWidget> SRPGAsyncAssetClassGraphPin::GetDefaultValueWidget()
{
	return SNew(SComboButton)
		.ButtonStyle(FAppStyle::Get(), "PropertyEditor.AssetComboStyle")
		.ContentPadding(FMargin(2.0f, 2.0f, 2.0f, 1.0f))
		.Visibility(this, &SGraphPin::GetDefaultValueVisibility)
		.OnGetMenuContent(this, &SRPGAsyncAssetClassGraphPin::BuildClassMenu)
		.ButtonContent()
		[
			SNew(STextBlock)
			.Font(FAppStyle::GetFontStyle("PropertyWindow.NormalFont"))
			.Text(this, &SRPGAsyncAssetClassGraphPin::GetSelectedClassLabel)
		];
}

TSharedRef<SWidget> SRPGAsyncAssetClassGraphPin::BuildClassMenu()
{
	FMenuBuilder Menu(true, nullptr);
	Menu.AddMenuEntry(GetAssetClassLabel(nullptr), FText::GetEmpty(), FSlateIcon(),
		FUIAction(FExecuteAction::CreateSP(this, &SRPGAsyncAssetClassGraphPin::SelectClass, TWeakObjectPtr<UClass>())));
	for (UClass* Class : GetAssetClassChoices())
	{
		Menu.AddMenuEntry(GetAssetClassLabel(Class), FText::GetEmpty(), FSlateIcon(),
			FUIAction(FExecuteAction::CreateSP(this, &SRPGAsyncAssetClassGraphPin::SelectClass, TWeakObjectPtr<UClass>(Class))));
	}
	return Menu.MakeWidget();
}

FText SRPGAsyncAssetClassGraphPin::GetSelectedClassLabel() const
{
	return GetAssetClassLabel(Cast<UClass>(GraphPinObj->DefaultObject));
}

void SRPGAsyncAssetClassGraphPin::SelectClass(TWeakObjectPtr<UClass> Class)
{
	UClass* NewClass = Class.Get();
	if (!GraphPinObj || GraphPinObj->IsPendingKill() || !IsEditingEnabled() ||
		Class.IsStale() || GraphPinObj->DefaultObject == NewClass)
	{
		return;
	}

	if (const UEdGraphSchema* Schema = GraphPinObj->GetSchema())
	{
		const FScopedTransaction Transaction(LOCTEXT("ChangeAssetClass", "Change RPG Asset Class"));
		GraphPinObj->Modify();
		Schema->TrySetDefaultObject(*GraphPinObj, NewClass);
	}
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
