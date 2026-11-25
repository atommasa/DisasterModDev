// Copyright Ironic Studio. All Rights Reserved.

#include "MaterialParameterOverridesCustomization.h"
#include "Materials/MaterialParameterOverrides.h"
#include "UObject/UnrealType.h"
#include "UObject/UObjectGlobals.h"
#include <type_traits>
#include "Materials/MaterialInterface.h"
#include "Engine/Texture.h"
#include "PropertyHandle.h"
#include "IPropertyUtilities.h"
#include "IDetailChildrenBuilder.h"
#include "IDetailPropertyRow.h"
#include "DetailWidgetRow.h"
#include "ScopedTransaction.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SButton.h"
#include "Widgets/Text/STextBlock.h"

namespace MaterialParameterEditor
{
	struct FContext
	{
		FMaterialParameterOverrides* Data = nullptr;
		UMaterialInterface* Source = nullptr;
		const FMaterialParameterOverrides* Defaults = nullptr;
		TArray<TWeakObjectPtr<UObject>> Objects;
	};

	struct FResolvedProperty
	{
		FProperty* Property = nullptr;
		void* Address = nullptr;
	};

	// Paths are relative to the containing struct, with the selected object as a fallback scope.
	static FResolvedProperty Resolve(void* Container, UStruct* Scope, const FString& Path, FContext& Context)
	{
		TArray<FString> Segments;
		Path.ParseIntoArray(Segments, TEXT("."), true);
		for (int32 Index = 0; Container && Scope && Index < Segments.Num(); ++Index)
		{
			FProperty* Property = FindFProperty<FProperty>(Scope, FName(*Segments[Index]));
			if (!Property) { return {}; }
			void* Address = Property->ContainerPtrToValuePtr<void>(Container);
			if (Index == Segments.Num() - 1) { return { Property, Address }; }
			if (const auto* Struct = CastField<FStructProperty>(Property)) { Container = Address; Scope = Struct->Struct; }
			else if (const auto* Object = CastField<FObjectPropertyBase>(Property))
			{
				UObject* Value = CastField<FSoftObjectProperty>(Property) ?
					static_cast<FSoftObjectPtr*>(Address)->LoadSynchronous() : Object->GetObjectPropertyValue(Address);
				if (!Value) { return {}; }
				Context.Objects.AddUnique(Value);
				Container = Value;
				Scope = Value->GetClass();
			}
			else { return {}; }
		}
		return {};
	}

	static FContext GetContext(const TSharedRef<IPropertyHandle>& Handle)
	{
		FContext Context;
		TArray<void*> Raw;
		Handle->AccessRawData(Raw);
		if (Raw.Num() != 1 || !Raw[0]) { return Context; }
		Context.Data = static_cast<FMaterialParameterOverrides*>(Raw[0]);
		TArray<UObject*> Objects;
		Handle->GetOuterObjects(Objects);
		if (Objects.Num() != 1 || !IsValid(Objects[0])) { return Context; }
		UObject* Owner = Objects[0];
		Context.Objects.Add(Owner);
		void* Container = Owner;
		UStruct* Scope = Owner->GetClass();
		if (const auto Parent = Handle->GetParentHandle())
		{
			if (const auto* Struct = CastField<FStructProperty>(Parent->GetProperty()))
			{
				TArray<void*> Values;
				Parent->AccessRawData(Values);
				if (Values.Num() == 1 && Values[0]) { Container = Values[0]; Scope = Struct->Struct; }
			}
		}
		auto Find = [&](const TCHAR* Key)
		{
			const FString Path = Handle->GetProperty()->GetMetaData(Key);
			FResolvedProperty Result = Resolve(Container, Scope, Path, Context);
			return Result.Property ? Result : Resolve(Owner, Owner->GetClass(), Path, Context);
		};
		const FResolvedProperty Source = Find(TEXT("MaterialSource"));
		if (const auto* Object = CastField<FObjectPropertyBase>(Source.Property))
		{
			Context.Source = Cast<UMaterialInterface>(CastField<FSoftObjectProperty>(Source.Property) ?
				static_cast<FSoftObjectPtr*>(Source.Address)->LoadSynchronous() : Object->GetObjectPropertyValue(Source.Address));
			if (Context.Source) { Context.Objects.AddUnique(Context.Source); }
		}
		const FResolvedProperty Defaults = Find(TEXT("MaterialParameterDefaults"));
		if (const auto* Struct = CastField<FStructProperty>(Defaults.Property))
		{
			if (Struct->Struct == FMaterialParameterOverrides::StaticStruct() && Defaults.Address != Context.Data)
			{
				Context.Defaults = static_cast<FMaterialParameterOverrides*>(Defaults.Address);
			}
		}
		return Context;
	}

	template<typename ValueType>
	static void GetInherited(const FContext& Context, EMaterialParameterType Type, const FMaterialParameterInfo& Info, ValueType& Value)
	{
		if constexpr (std::is_same_v<ValueType, float>) { Context.Source->GetScalarParameterValue(Info, Value); }
		else if constexpr (std::is_same_v<ValueType, FLinearColor>) { Context.Source->GetVectorParameterValue(Info, Value); }
		else { Context.Source->GetTextureParameterValue(Info, Value); }
		if (!Context.Defaults) { return; }
		auto Find = [&Info, &Value](const auto& Entries)
		{
			for (const auto& Entry : Entries) { if (Entry.Parameter == Info) { Value = Entry.Value; break; } }
		};
		const auto& Parameters = *Context.Defaults;
		if constexpr (std::is_same_v<ValueType, float>) { Find(Parameters.ScalarParameters); }
		else if constexpr (std::is_same_v<ValueType, FLinearColor>) { Find(Parameters.VectorParameters); }
		else
		{
			for (const auto& Entry : Parameters.TextureParameters)
			{
				if (Entry.Parameter == Info) { Value = Entry.Value.LoadSynchronous(); break; }
			}
		}
	}

	static FName ArrayName(EMaterialParameterType Type)
	{
		if (Type == EMaterialParameterType::Scalar) { return TEXT("ScalarParameters"); }
		if (Type == EMaterialParameterType::Vector) { return TEXT("VectorParameters"); }
		return TEXT("TextureParameters");
	}

	static FString ParameterName(const FMaterialParameterInfo& Info)
	{
		FString Name = Info.Name.ToString();
		if (Info.Association != EMaterialParameterAssociation::GlobalParameter)
		{
			const TCHAR* Association = Info.Association == EMaterialParameterAssociation::LayerParameter ? TEXT("Layer") : TEXT("Blend");
			Name += FString::Printf(TEXT(" (%s %d)"), Association, Info.Index);
		}
		return Name;
	}

	static int32 FindOverride(const FMaterialParameterOverrides& Data, EMaterialParameterType Type, const FMaterialParameterInfo& Info)
	{
		auto Matches = [&Info](const auto& Entry) { return Entry.Parameter == Info; };
		if (Type == EMaterialParameterType::Scalar) { return Data.ScalarParameters.IndexOfByPredicate(Matches); }
		if (Type == EMaterialParameterType::Vector) { return Data.VectorParameters.IndexOfByPredicate(Matches); }
		return Data.TextureParameters.IndexOfByPredicate(Matches);
	}

	static void SetOverridden(TSharedRef<IPropertyHandle> Handle, TSharedPtr<IPropertyUtilities> Utilities,
		EMaterialParameterType Type, FMaterialParameterInfo Info, bool bOverride)
	{
		FMaterialParameterOverrides* Data = GetContext(Handle).Data;
		if (!Data || (FindOverride(*Data, Type, Info) != INDEX_NONE) == bOverride) { return; }
		if (bOverride)
		{
			const FContext Context = GetContext(Handle);
			if (!Context.Source) { return; }
			TArray<FMaterialParameterInfo> Infos;
			TArray<FGuid> Ids;
			Context.Source->GetAllParameterInfoOfType(Type, Infos, Ids);
			if (!Infos.Contains(Info)) { return; }
		}
		const FScopedTransaction Transaction(NSLOCTEXT("MaterialParameters", "Override", "Change material parameter override"));
		Handle->NotifyPreChange();
		if (Type == EMaterialParameterType::Scalar)
		{
			if (bOverride)
			{
				auto& Entry = Data->ScalarParameters.AddDefaulted_GetRef();
				Entry.Parameter = Info;
				GetInherited(GetContext(Handle), Type, Info, Entry.Value);
			}
			else { Data->ScalarParameters.RemoveAll([&Info](const auto& Entry) { return Entry.Parameter == Info; }); }
		}
		else if (Type == EMaterialParameterType::Vector)
		{
			if (bOverride)
			{
				auto& Entry = Data->VectorParameters.AddDefaulted_GetRef();
				Entry.Parameter = Info;
				GetInherited(GetContext(Handle), Type, Info, Entry.Value);
			}
			else { Data->VectorParameters.RemoveAll([&Info](const auto& Entry) { return Entry.Parameter == Info; }); }
		}
		else
		{
			if (bOverride)
			{
				auto& Entry = Data->TextureParameters.AddDefaulted_GetRef();
				Entry.Parameter = Info;
				UTexture* Texture = nullptr;
				GetInherited(GetContext(Handle), Type, Info, Texture);
				Entry.Value = Texture;
			}
			else { Data->TextureParameters.RemoveAll([&Info](const auto& Entry) { return Entry.Parameter == Info; }); }
		}
		Handle->NotifyPostChange(EPropertyChangeType::ValueSet);
		Handle->NotifyFinishedChangingProperties();
		if (Utilities) { Utilities->RequestForceRefresh(); }
	}

	static FText InheritedValue(const FContext& Context, EMaterialParameterType Type, const FMaterialParameterInfo& Info)
	{
		if (Type == EMaterialParameterType::Scalar)
		{
			float Value = 0.f;
			GetInherited(Context, Type, Info, Value);
			return FText::AsNumber(Value);
		}
		if (Type == EMaterialParameterType::Vector)
		{
			FLinearColor Value;
			GetInherited(Context, Type, Info, Value);
			return FText::FromString(Value.ToString());
		}
		UTexture* Texture = nullptr;
		GetInherited(Context, Type, Info, Texture);
		return FText::FromString(GetNameSafe(Texture));
	}

	static void AddParameterRow(TSharedRef<IPropertyHandle> Handle, IDetailChildrenBuilder& Builder,
		TSharedPtr<IPropertyUtilities> Utilities, EMaterialParameterType Type, const FMaterialParameterInfo& Info, bool bAvailable)
	{
		FMaterialParameterOverrides* Data = GetContext(Handle).Data;
		if (!Data) { return; }
		const FString Kind = Type == EMaterialParameterType::Scalar ? TEXT("Scalar") :
			(Type == EMaterialParameterType::Vector ? TEXT("Vector") : TEXT("Texture"));
		const FText Label = FText::FromString(Kind + TEXT(" / ") + ParameterName(Info));
		const int32 Index = FindOverride(*Data, Type, Info);
		auto Toggle = [Handle, Utilities, Type, Info](bool bOverride) { SetOverridden(Handle, Utilities, Type, Info, bOverride); };
		if (Index != INDEX_NONE && bAvailable)
		{
			const auto Array = Handle->GetChildHandle(ArrayName(Type))->AsArray();
			const auto Value = Array->GetElement(Index)->GetChildHandle(TEXT("Value"));
			IDetailPropertyRow& Row = Builder.AddProperty(Value.ToSharedRef());
			TSharedPtr<SWidget> DefaultName;
			TSharedPtr<SWidget> DefaultValue;
			Row.GetDefaultWidgets(DefaultName, DefaultValue);
			Row.CustomWidget().NameContent()
			[
				SNew(SCheckBox).IsChecked(ECheckBoxState::Checked)
				.OnCheckStateChanged_Lambda([Toggle](ECheckBoxState State) { Toggle(State == ECheckBoxState::Checked); })
				[SNew(STextBlock).Text(Label)]
			]
			.ValueContent()[DefaultValue.ToSharedRef()];
			Row.OverrideResetToDefault(FResetToDefaultOverride::Create(TAttribute<bool>(true), FSimpleDelegate::CreateLambda([Toggle]() { Toggle(false); })));
			return;
		}
		if (!bAvailable)
		{
			Builder.AddCustomRow(Label).RowTag(FName(*(TEXT("Unavailable_") + Kind + TEXT("_") + ParameterName(Info))))
				.NameContent()[SNew(STextBlock).Text(Label)]
				.ValueContent()[SNew(SButton).Text(FText::FromString(TEXT("Remove unavailable override")))
				.OnClicked_Lambda([Toggle]() { Toggle(false); return FReply::Handled(); })];
			return;
		}

		Builder.AddCustomRow(Label).RowTag(FName(*(TEXT("MaterialParameter_") + Kind + TEXT("_") + ParameterName(Info)))).NameContent()
		[
			SNew(SCheckBox).IsChecked(ECheckBoxState::Unchecked)
			.ToolTipText(FText::FromString(TEXT("Save an independent override. Unchecked parameters inherit the defaults layer or source MI.")))
			.OnCheckStateChanged_Lambda([Toggle](ECheckBoxState State) { Toggle(State == ECheckBoxState::Checked); })
			[SNew(STextBlock).Text(Label)]
		]
		.ValueContent()[SNew(STextBlock)
			.Text_Lambda([Handle, Type, Info]()
			{
				const FContext Context = GetContext(Handle);
				return Context.Source ? InheritedValue(Context, Type, Info) : FText::GetEmpty();
			})
			.ToolTipText(FText::FromString(TEXT("Inherited from the optional defaults layer, then the source material instance.")))];
	}

	void BuildMaterialParameterRows(TSharedRef<IPropertyHandle> Handle, IDetailChildrenBuilder& Builder,
		TSharedPtr<IPropertyUtilities> Utilities)
	{
		const FContext Context = GetContext(Handle);
		FMaterialParameterOverrides* Data = Context.Data;
		UMaterialInterface* Source = Context.Source;

		if (!Data) { return; }
		if (!Source)
		{
			Builder.AddCustomRow(FText::FromString(TEXT("Parameters"))).WholeRowContent()
			[SNew(STextBlock).Text(FText::FromString(TEXT("No source material is available. Select the material referenced by MaterialSource ")
				TEXT("to list its parameters, ")
				TEXT("or author explicit parameter identities below. Unchecked parameters inherit their current defaults."))).AutoWrapText(true)];
			for (const FName Name : { FName(TEXT("ScalarParameters")), FName(TEXT("VectorParameters")), FName(TEXT("TextureParameters")) })
			{
				Builder.AddProperty(Handle->GetChildHandle(Name).ToSharedRef());
			}
			return;
		}
		Builder.AddCustomRow(FText::FromString(TEXT("Refresh Parameters"))).WholeRowContent()
		[SNew(SButton).Text(FText::FromString(TEXT("Refresh Parameters")))
			.ToolTipText(FText::FromString(TEXT("Refresh the parameter list after editing the source material in another tab.")))
			.OnClicked_Lambda([Utilities]() { if (Utilities) { Utilities->RequestForceRefresh(); } return FReply::Handled(); })];
		for (const EMaterialParameterType Type : { EMaterialParameterType::Scalar, EMaterialParameterType::Vector, EMaterialParameterType::Texture })
		{
			TArray<FMaterialParameterInfo> Infos;
			TArray<FGuid> Ids;
			Source->GetAllParameterInfoOfType(Type, Infos, Ids);
			Infos.Sort([](const auto& A, const auto& B) { return A.ToString() < B.ToString(); });
			for (const auto& Info : Infos)
			{

				AddParameterRow(Handle, Builder, Utilities, Type, Info, true);
			}
			auto AddStale = [&](const auto& Entries)
			{
				for (const auto& Entry : Entries)
				{
					if (!Infos.Contains(Entry.Parameter)) { AddParameterRow(Handle, Builder, Utilities, Type, Entry.Parameter, false); }
				}
			};
			if (Type == EMaterialParameterType::Scalar) { AddStale(Data->ScalarParameters); }
			else if (Type == EMaterialParameterType::Vector) { AddStale(Data->VectorParameters); }
			else { AddStale(Data->TextureParameters); }
		}
		const EMaterialParameterType SourceOnlyTypes[] = {
			EMaterialParameterType::StaticSwitch, EMaterialParameterType::StaticComponentMask, EMaterialParameterType::DoubleVector,
			EMaterialParameterType::TextureCollection, EMaterialParameterType::Font, EMaterialParameterType::RuntimeVirtualTexture,
			EMaterialParameterType::SparseVolumeTexture, EMaterialParameterType::ParameterCollection
		};
		for (const EMaterialParameterType Type : SourceOnlyTypes)
		{
			TArray<FMaterialParameterInfo> StaticInfos;
			TArray<FGuid> Ids;
			Source->GetAllParameterInfoOfType(Type, StaticInfos, Ids);
			for (const auto& Info : StaticInfos)
			{
				const bool bStatic = Type == EMaterialParameterType::StaticSwitch || Type == EMaterialParameterType::StaticComponentMask;
				const FString Suffix = bStatic ? TEXT(" (static parameter; requires a source MI variant)")
					: TEXT(" (not supported by the shared dynamic parameter editor)");
				Builder.AddCustomRow(FText::FromString(Info.Name.ToString())).WholeRowContent()
				[SNew(STextBlock).Text(FText::FromString(ParameterName(Info) + Suffix)).AutoWrapText(true)];
			}
		}
	}
}

TSharedRef<IPropertyTypeCustomization> FMaterialParameterOverridesCustomization::MakeInstance()
{
	return MakeShared<FMaterialParameterOverridesCustomization>();
}

FMaterialParameterOverridesCustomization::~FMaterialParameterOverridesCustomization()
{
	FCoreUObjectDelegates::OnObjectPropertyChanged.Remove(PropertyChanged);
	FCoreUObjectDelegates::OnObjectTransacted.Remove(ObjectTransacted);
}

void FMaterialParameterOverridesCustomization::CustomizeHeader(TSharedRef<IPropertyHandle> Handle, FDetailWidgetRow& Row,
	IPropertyTypeCustomizationUtils& Utils)
{
	Row.NameContent()[Handle->CreatePropertyNameWidget()];
}

void FMaterialParameterOverridesCustomization::CustomizeChildren(TSharedRef<IPropertyHandle> Handle, IDetailChildrenBuilder& Builder,
	IPropertyTypeCustomizationUtils& Utils)
{
	const TWeakPtr<IPropertyUtilities> Utilities = Utils.GetPropertyUtilities();
	const auto Context = MaterialParameterEditor::GetContext(Handle);
	TArray<FName> Dependencies;
	for (const TCHAR* Key : { TEXT("MaterialSource"), TEXT("MaterialParameterDefaults") })
	{
		TArray<FString> Segments;
		Handle->GetProperty()->GetMetaData(Key).ParseIntoArray(Segments, TEXT("."), true);
		if (!Segments.IsEmpty()) { Dependencies.AddUnique(FName(*Segments[0])); }
	}
	const auto Objects = Context.Objects;
	FCoreUObjectDelegates::OnObjectPropertyChanged.Remove(PropertyChanged);
	PropertyChanged = FCoreUObjectDelegates::OnObjectPropertyChanged.AddLambda(
		[Objects, Dependencies, Utilities](UObject* Object, FPropertyChangedEvent& Event)
		{
			const int32 Index = Objects.IndexOfByPredicate([Object](const auto& Entry) { return Entry.Get() == Object; });
			if (Index == INDEX_NONE) { return; }
			if (Index == 0 && Event.Property && !Dependencies.Contains(Event.Property->GetFName()) &&
				(!Event.MemberProperty || !Dependencies.Contains(Event.MemberProperty->GetFName()))) { return; }
			if (const auto Pinned = Utilities.Pin()) { Pinned->RequestForceRefresh(); }
		});
	FCoreUObjectDelegates::OnObjectTransacted.Remove(ObjectTransacted);
	ObjectTransacted = FCoreUObjectDelegates::OnObjectTransacted.AddLambda(
		[Objects, Utilities](UObject* Object, const FTransactionObjectEvent&)
		{
			if (!Objects.ContainsByPredicate([Object](const auto& Entry) { return Entry.Get() == Object; })) { return; }
			if (const auto Pinned = Utilities.Pin()) { Pinned->RequestForceRefresh(); }
		});
	MaterialParameterEditor::BuildMaterialParameterRows(Handle, Builder, Utils.GetPropertyUtilities());
}
