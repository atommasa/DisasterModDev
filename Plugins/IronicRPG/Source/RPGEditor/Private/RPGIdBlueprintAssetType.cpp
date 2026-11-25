// Copyright Ironic Studio. All Rights Reserved.

#include "RPGIdBlueprintAssetType.h"

#include "Assets/RPGAssetManager.h"
#include "BlueprintEditor.h"
#include "BlueprintEditorModule.h"
#include "DataTypes/RPGId.h"
#include "DetailCategoryBuilder.h"
#include "DetailLayoutBuilder.h"
#include "DetailWidgetRow.h"
#include "Editor.h"
#include "EdGraphSchema_K2.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "IDetailCustomization.h"
#include "IPropertyUtilities.h"
#include "K2Node_CallFunction.h"
#include "K2Node_FunctionEntry.h"
#include "K2Node_Variable.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/StructureEditorUtils.h"
#include "Misc/CoreDelegates.h"
#include "ScopedTransaction.h"
#include "UObject/PropertyWrapper.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Text/STextBlock.h"

#define LOCTEXT_NAMESPACE "RPGIdBlueprintAssetType"

namespace RPGIdBlueprintAssetType
{
namespace
{
	const FString InputMetadataPrefix = TEXT("RPGIdAssetType.");
	FDelegateHandle MemberCustomizationHandle;
	FDelegateHandle FunctionCustomizationHandle;
	FDelegateHandle PostEngineInitHandle;

	FName GetInputMetadataKey(FName PinName)
	{
		return FName(InputMetadataPrefix + PinName.ToString());
	}

	UK2Node_FunctionEntry* FindEntry(UObject* Object)
	{
		if (UK2Node_FunctionEntry* Entry = Cast<UK2Node_FunctionEntry>(Object))
		{
			return Entry;
		}
		if (UEdGraph* Graph = Cast<UEdGraph>(Object))
		{
			for (UEdGraphNode* Node : Graph->Nodes)
			{
				if (UK2Node_FunctionEntry* Entry = Cast<UK2Node_FunctionEntry>(Node))
				{
					return Entry;
				}
			}
		}
		return nullptr;
	}

	TArray<FName> GetRPGIdInputs(const UK2Node_FunctionEntry& Entry)
	{
		TArray<FName> Names;
		for (const TSharedPtr<FUserPinInfo>& Pin : Entry.UserDefinedPins)
		{
			if (Pin && IsSingleRPGId(Pin->PinType))
			{
				Names.Add(Pin->PinName);
			}
		}
		return Names;
	}

	TArray<FName> GetReferenceInputs(const UK2Node_FunctionEntry& Entry, const TArray<FName>& Inputs)
	{
		return Inputs.FilterByPredicate([&Entry](FName Name)
		{
			const UEdGraphPin* Pin = Entry.FindPin(Name, EGPD_Output);
			return Pin && Pin->PinType.bIsReference;
		});
	}

	FText GetTypeLabel(FName Type)
	{
		return Type.IsNone() ? LOCTEXT("AnyType", "Any Type") : FText::FromName(Type);
	}

	void AddTypeRow(IDetailCategoryBuilder& Category, FName RowName, const FText& Label, const TSharedRef<SWidget>& Selector)
	{
		Category.AddCustomRow(Label).RowTag(RowName)
		.NameContent()
		[
			SNew(STextBlock).Font(IDetailLayoutBuilder::GetDetailFont()).Text(Label)
		]
		.ValueContent().MinDesiredWidth(150)
		[
			Selector
		];
	}

	class FMemberDetails : public IDetailCustomization
	{
	public:
		explicit FMemberDetails(TSharedPtr<IBlueprintEditor> InEditor)
			: Editor(StaticCastSharedPtr<FBlueprintEditor>(InEditor))
		{
		}

		virtual void CustomizeDetails(IDetailLayoutBuilder& Layout) override
		{
			const TSharedPtr<FBlueprintEditor> BlueprintEditor = Editor.Pin();
			UBlueprint* Blueprint = BlueprintEditor ? BlueprintEditor->GetBlueprintObj() : nullptr;
			TArray<TWeakObjectPtr<UObject>> Objects;
			Layout.GetObjectsBeingCustomized(Objects);
			const UPropertyWrapper* Wrapper = Objects.Num() == 1 ? Cast<UPropertyWrapper>(Objects[0].Get()) : nullptr;
			const UK2Node_Variable* Variable = Objects.Num() == 1 ? Cast<UK2Node_Variable>(Objects[0].Get()) : nullptr;
			const FProperty* Property = Wrapper ? Wrapper->GetProperty() : (Variable ? Variable->GetPropertyForVariable() : nullptr);
			const int32 Index = Blueprint && Property ? FBlueprintEditorUtils::FindNewVariableIndex(Blueprint, Property->GetFName()) : INDEX_NONE;
			if (Index == INDEX_NONE || !IsSingleRPGId(Blueprint->NewVariables[Index].VarType) ||
				(Property->GetOwnerStruct() != Blueprint->SkeletonGeneratedClass && Property->GetOwnerStruct() != Blueprint->GeneratedClass))
			{
				return;
			}

			const FName Name = Property->GetFName();
			const TWeakObjectPtr<UBlueprint> WeakBlueprint = Blueprint;
			const FText Label = LOCTEXT("AssetType", "Asset Type");
			AddTypeRow(Layout.EditCategory("Variable"), TEXT("RPGIdAssetType"), Label, CreateTypeSelector(
				[WeakBlueprint, Name]()
				{
					FString Value;
					if (const UBlueprint* Owner = WeakBlueprint.Get())
					{
						FBlueprintEditorUtils::GetBlueprintVariableMetaData(Owner, Name, nullptr, ID_TYPE_TAG, Value);
					}
					return FName(Value);
				},
				[WeakBlueprint, Name](FName Type)
				{
					if (UBlueprint* Owner = WeakBlueprint.Get())
					{
						SetMemberType(*Owner, Name, Type);
					}
				},
				TAttribute<bool>::CreateLambda([WeakEditor = Editor]()
				{
					const TSharedPtr<FBlueprintEditor> Pinned = WeakEditor.Pin();
					return Pinned && Pinned->InEditingMode();
				})));
		}

	private:
		TWeakPtr<FBlueprintEditor> Editor;
	};

	class FFunctionDetails : public IDetailCustomization
	{
	public:
		explicit FFunctionDetails(TSharedPtr<IBlueprintEditor> InEditor)
			: Editor(StaticCastSharedPtr<FBlueprintEditor>(InEditor))
		{
		}

		virtual ~FFunctionDetails() override
		{
			RemoveChangeListeners();
		}

		virtual void CustomizeDetails(IDetailLayoutBuilder& Layout) override
		{
			RemoveChangeListeners();
			TArray<TWeakObjectPtr<UObject>> Objects;
			Layout.GetObjectsBeingCustomized(Objects);
			UObject* Object = Objects.Num() == 1 ? Objects[0].Get() : nullptr;
			if (const UK2Node_CallFunction* Call = Cast<UK2Node_CallFunction>(Object))
			{
				Object = FindObjectFast<UEdGraph>(Call->GetBlueprint(), Call->FunctionReference.GetMemberName());
			}
			UK2Node_FunctionEntry* Node = FindEntry(Object);
			if (!Node || !Node->IsEditable())
			{
				return;
			}

			Entry = Node;
			Owner = FBlueprintEditorUtils::FindBlueprintForNode(Node);
			Inputs = GetRPGIdInputs(*Node);
			ReferenceInputs = GetReferenceInputs(*Node, Inputs);
			Utilities = Layout.GetPropertyUtilities();
			PinRenamedHandle = Node->OnUserDefinedPinRenamed().AddRaw(this, &FFunctionDetails::OnPinRenamed);
			if (UBlueprint* Blueprint = Owner.Get())
			{
				BlueprintChangedHandle = Blueprint->OnChanged().AddRaw(this, &FFunctionDetails::OnBlueprintChanged);
			}

			// Kismet does not construct a default-value widget for reference inputs.
			for (const FName Input : ReferenceInputs)
			{
				const FText Label = FText::Format(LOCTEXT("ReferenceInputType", "{0} Asset Type"), FText::FromName(Input));
				AddTypeRow(Layout.EditCategory("Inputs"), Input, Label, CreateInputTypeSelector(*Node, Input,
					TAttribute<bool>::CreateLambda([WeakEditor = Editor]()
					{
						const TSharedPtr<FBlueprintEditor> Pinned = WeakEditor.Pin();
						return Pinned && Pinned->InEditingMode();
					})));
			}
		}

	private:
		void RemoveChangeListeners()
		{
			if (UK2Node_FunctionEntry* Node = Entry.Get())
			{
				Node->OnUserDefinedPinRenamed().Remove(PinRenamedHandle);
			}
			if (UBlueprint* Blueprint = Owner.Get())
			{
				Blueprint->OnChanged().Remove(BlueprintChangedHandle);
			}
			Entry.Reset();
			Owner.Reset();
		}

		void OnPinRenamed(UK2Node* Node, FName OldName, FName NewName)
		{
			UK2Node_FunctionEntry* FunctionEntry = Entry.Get();
			const FName OldKey = GetInputMetadataKey(OldName);
			if (FunctionEntry && OldName != NewName && FunctionEntry->MetaData.HasMetaData(OldKey))
			{
				FunctionEntry->Modify();
				FString Type = FunctionEntry->MetaData.GetMetaData(OldKey);
				FunctionEntry->MetaData.RemoveMetaData(OldKey);
				FunctionEntry->MetaData.SetMetaData(GetInputMetadataKey(NewName), MoveTemp(Type));
			}
		}

		void OnBlueprintChanged(UBlueprint* Blueprint)
		{
			UK2Node_FunctionEntry* Node = Entry.Get();
			if (!Node)
			{
				return;
			}
			TArray<FName> CurrentInputs = GetRPGIdInputs(*Node);
			TArray<FName> CurrentReferenceInputs = GetReferenceInputs(*Node, CurrentInputs);
			if (CurrentInputs == Inputs && CurrentReferenceInputs == ReferenceInputs)
			{
				return;
			}
			for (const FName Previous : Inputs)
			{
				const FName Key = GetInputMetadataKey(Previous);
				if (!GIsTransacting && !CurrentInputs.Contains(Previous) && Node->MetaData.HasMetaData(Key))
				{
					Node->Modify();
					Node->MetaData.RemoveMetaData(Key);
				}
			}
			Inputs = MoveTemp(CurrentInputs);
			ReferenceInputs = MoveTemp(CurrentReferenceInputs);
			if (const TSharedPtr<IPropertyUtilities> PropertyUtilities = Utilities.Pin())
			{
				PropertyUtilities->RequestForceRefresh();
			}
		}

	private:
		TWeakPtr<FBlueprintEditor> Editor;
		TWeakPtr<IPropertyUtilities> Utilities;
		TWeakObjectPtr<UK2Node_FunctionEntry> Entry;
		TWeakObjectPtr<UBlueprint> Owner;
		TArray<FName> Inputs;
		TArray<FName> ReferenceInputs;
		FDelegateHandle PinRenamedHandle;
		FDelegateHandle BlueprintChangedHandle;
	};
}

TSharedRef<SWidget> CreateTypeSelector(TFunction<FName()> Read, TFunction<void(FName)> Write, TAttribute<bool> IsEnabled)
{
	return SNew(SComboButton)
		.Tag(TEXT("RPGIdAssetTypeSelector"))
		.IsEnabled(IsEnabled)
		.ToolTipText(LOCTEXT("TypeTip", "Restricts the RPG ID asset picker to the selected asset type."))
		.OnGetMenuContent_Lambda([Read, Write]()
		{
			TArray<FName> Types = URPGAssetManager::Get().GetAllAssetTypes();
			Types.Sort(FNameLexicalLess());
			Types.Insert(NAME_None, 0);
			FMenuBuilder Menu(true, nullptr);
			for (const FName Type : Types)
			{
				Menu.AddMenuEntry(GetTypeLabel(Type), FText::GetEmpty(), FSlateIcon(),
					FUIAction(FExecuteAction::CreateLambda([Write, Type]() { Write(Type); }), FCanExecuteAction(),
						FIsActionChecked::CreateLambda([Read, Type]() { return Read() == Type; })),
					NAME_None, EUserInterfaceActionType::RadioButton);
			}
			return Menu.MakeWidget();
		})
		.ButtonContent()
		[
			SNew(STextBlock).Font(IDetailLayoutBuilder::GetDetailFont()).Text_Lambda([Read]() { return GetTypeLabel(Read()); })
		];
}

TSharedRef<SWidget> CreateInputTypeSelector(UK2Node_FunctionEntry& Entry, FName PinName, TAttribute<bool> IsEnabled)
{
	const TWeakObjectPtr<UK2Node_FunctionEntry> WeakEntry = &Entry;
	return CreateTypeSelector(
		[WeakEntry, PinName]()
		{
			const UK2Node_FunctionEntry* Node = WeakEntry.Get();
			return Node ? GetInputType(*Node, PinName) : NAME_None;
		},
		[WeakEntry, PinName](FName Type)
		{
			if (UK2Node_FunctionEntry* Node = WeakEntry.Get())
			{
				SetInputType(*Node, PinName, Type);
			}
		}, IsEnabled);
}

bool SetStructMemberType(UUserDefinedStruct& Struct, FGuid MemberGuid, FName Type)
{
	const FProperty* Property = FStructureEditorUtils::GetPropertyByGuid(&Struct, MemberGuid);
	const FStructProperty* StructProperty = CastField<FStructProperty>(Property);
	return StructProperty && StructProperty->Struct == FRPGId::StaticStruct() &&
		FStructureEditorUtils::SetMetaData(&Struct, MemberGuid, ID_TYPE_TAG, Type.IsNone() ? FString() : Type.ToString());
}

void Register()
{
	if (IsRunningCommandlet())
	{
		return;
	}
	if (!GEditor)
	{
		// Kismet registers undo handlers during startup and requires the editor engine.
		PostEngineInitHandle = FCoreDelegates::GetOnPostEngineInit().AddStatic(&Register);
		return;
	}

	FBlueprintEditorModule& Module = FModuleManager::LoadModuleChecked<FBlueprintEditorModule>("Kismet");
	MemberCustomizationHandle = Module.RegisterVariableCustomization(FStructProperty::StaticClass(),
		FOnGetVariableCustomizationInstance::CreateLambda([](TSharedPtr<IBlueprintEditor> Editor) { return MakeShared<FMemberDetails>(Editor); }));
	FunctionCustomizationHandle = Module.RegisterFunctionCustomization(UK2Node_FunctionEntry::StaticClass(),
		FOnGetFunctionCustomizationInstance::CreateLambda([](TSharedPtr<IBlueprintEditor> Editor) { return MakeShared<FFunctionDetails>(Editor); }));
}

void Unregister()
{
	FCoreDelegates::GetOnPostEngineInit().Remove(PostEngineInitHandle);
	if (FBlueprintEditorModule* Module = FModuleManager::GetModulePtr<FBlueprintEditorModule>("Kismet"))
	{
		Module->UnregisterVariableCustomization(FStructProperty::StaticClass(), MemberCustomizationHandle);
		Module->UnregisterFunctionCustomization(UK2Node_FunctionEntry::StaticClass(), FunctionCustomizationHandle);
	}
}

bool IsSingleRPGId(const FEdGraphPinType& Type)
{
	return Type.PinCategory == UEdGraphSchema_K2::PC_Struct && Type.PinSubCategoryObject == FRPGId::StaticStruct() && !Type.IsContainer();
}

void SetMemberType(UBlueprint& Blueprint, FName MemberName, FName Type)
{
	const int32 Index = FBlueprintEditorUtils::FindNewVariableIndex(&Blueprint, MemberName);
	FString Previous;
	if (Index == INDEX_NONE || !IsSingleRPGId(Blueprint.NewVariables[Index].VarType))
	{
		return;
	}
	FBlueprintEditorUtils::GetBlueprintVariableMetaData(&Blueprint, MemberName, nullptr, ID_TYPE_TAG, Previous);
	if (FName(Previous) == Type)
	{
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("SetMemberType", "Set RPG ID Variable Asset Type"));
	Blueprint.Modify();
	if (Type.IsNone())
	{
		FBlueprintEditorUtils::RemoveBlueprintVariableMetaData(&Blueprint, MemberName, nullptr, ID_TYPE_TAG);
	}
	else
	{
		FBlueprintEditorUtils::SetBlueprintVariableMetaData(&Blueprint, MemberName, nullptr, ID_TYPE_TAG, Type.ToString());
	}
}

FName GetInputType(const UK2Node_FunctionEntry& Entry, FName PinName)
{
	const FName Key = GetInputMetadataKey(PinName);
	return Entry.MetaData.HasMetaData(Key) ? FName(Entry.MetaData.GetMetaData(Key)) : NAME_None;
}

FName GetInputType(const UFunction& Function, FName PinName)
{
	UBlueprint* Blueprint = Cast<UBlueprint>(Function.GetOwnerClass()->ClassGeneratedBy);
	if (Blueprint)
	{
		// The source entry also reflects unsaved edits while existing call nodes still reference the generated class.
		if (const UK2Node_FunctionEntry* Entry = FindEntry(FindObjectFast<UEdGraph>(Blueprint, Function.GetFName())))
		{
			return GetInputType(*Entry, PinName);
		}
	}
	return FName(Function.GetMetaData(GetInputMetadataKey(PinName)));
}

void SetInputType(UK2Node_FunctionEntry& Entry, FName PinName, FName Type)
{
	UBlueprint* Blueprint = FBlueprintEditorUtils::FindBlueprintForNode(&Entry);
	if (!Blueprint || GetInputType(Entry, PinName) == Type || !GetRPGIdInputs(Entry).Contains(PinName))
	{
		return;
	}

	const FScopedTransaction Transaction(LOCTEXT("SetInputType", "Set RPG ID Function Input Asset Type"));
	Blueprint->Modify();
	Entry.Modify();
	const FName Key = GetInputMetadataKey(PinName);
	if (Type.IsNone())
	{
		Entry.MetaData.RemoveMetaData(Key);
	}
	else
	{
		Entry.MetaData.SetMetaData(Key, Type.ToString());
	}
	FBlueprintEditorUtils::MarkBlueprintAsModified(Blueprint);
}
}

#undef LOCTEXT_NAMESPACE
