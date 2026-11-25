// Copyright Ironic Studio. All Rights Reserved.
#include "CharacterStateTreeReferenceCustomization.h"
#include "Characters/CharacterStateTreeConfig.h"
#include "Components/StateTreeAIComponentSchema.h"
#include "DetailWidgetRow.h"
#include "IDetailChildrenBuilder.h"
#include "IPropertyUtilities.h"
#include "PropertyBagDetails.h"
#include "PropertyCustomizationHelpers.h"
#include "StateTree.h"
#include "StateTreeDelegates.h"

namespace
{
	class FSoftStateTreeParametersDetails : public FPropertyBagInstanceDataDetails
	{
	public:
		FSoftStateTreeParametersDetails(TSharedPtr<IPropertyHandle> Reference, const TSharedPtr<IPropertyUtilities>& Utilities)
			: FPropertyBagInstanceDataDetails(Reference->GetChildHandle(GET_MEMBER_NAME_CHECKED(FRPGStateTreeReference, Parameters)), Utilities, true)
			, ReferenceHandle(Reference) {}

	protected:
		struct FOverrideProvider : IPropertyBagOverrideProvider
		{
			explicit FOverrideProvider(FRPGStateTreeReference& InReference) : Reference(InReference) {}
			virtual bool IsPropertyOverridden(FGuid Id) const override { return Reference.PropertyOverrides.Contains(Id); }
			virtual void SetPropertyOverride(FGuid Id, bool bOverridden) const override { Reference.SetPropertyOverridden(Id, bOverridden); }
			FRPGStateTreeReference& Reference;
		};
		virtual bool HasPropertyOverrides() const override { return true; }
		virtual void PreChangeOverrides() override { ReferenceHandle->NotifyPreChange(); }
		virtual void PostChangeOverrides() override
		{
			ReferenceHandle->NotifyPostChange(EPropertyChangeType::ValueSet);
			ReferenceHandle->NotifyFinishedChangingProperties();
		}
		virtual void EnumeratePropertyBags(TSharedPtr<IPropertyHandle> Handle, const EnumeratePropertyBagFuncRef& Func) const override
		{
			ReferenceHandle->EnumerateRawData([&Func](void* Raw, int32, int32)
			{
				if (auto* Reference = static_cast<FRPGStateTreeReference*>(Raw))
				{
					if (const UStateTree* Tree = Reference->StateTree.Get())
					{
						FOverrideProvider Provider(*Reference);
						return Func(Tree->GetDefaultParameters(), Reference->Parameters, Provider);
					}
				}
				return true;
			});
		}

	private:
		TSharedPtr<IPropertyHandle> ReferenceHandle;
	};
}

TSharedRef<IPropertyTypeCustomization> FCharacterStateTreeReferenceCustomization::MakeInstance()
{
	return MakeShared<FCharacterStateTreeReferenceCustomization>();
}

void FCharacterStateTreeReferenceCustomization::CustomizeHeader(
	TSharedRef<IPropertyHandle> Handle, FDetailWidgetRow& Row, IPropertyTypeCustomizationUtils& Utils)
{
	ReferenceHandle = Handle;
	Utilities = Utils.GetPropertyUtilities();
	const TSharedPtr<IPropertyHandle> TreeHandle = Handle->GetChildHandle(GET_MEMBER_NAME_CHECKED(FRPGStateTreeReference, StateTree));
	Row.NameContent()[Handle->CreatePropertyNameWidget()]
	.ValueContent().MinDesiredWidth(250)
	[
		SNew(SObjectPropertyEntryBox).PropertyHandle(TreeHandle).AllowedClass(UStateTree::StaticClass())
		.OnShouldFilterAsset_Lambda([](const FAssetData& Asset)
		{
			return !Asset.TagsAndValues.ContainsKeyValue(UE::StateTree::SchemaTag, UStateTreeAIComponentSchema::StaticClass()->GetPathName());
		})
	];
	TreeHandle->SetOnPropertyValueChanged(FSimpleDelegate::CreateSP(this, &FCharacterStateTreeReferenceCustomization::OnTreeChanged));
	UE::StateTree::Delegates::OnPostCompile.AddSP(this, &FCharacterStateTreeReferenceCustomization::OnTreeCompiled);
	// Only the editor loads the definition here to display its parameter layout.
	if (!GIsTransacting) { SyncParameters(); }
}

void FCharacterStateTreeReferenceCustomization::CustomizeChildren(
	TSharedRef<IPropertyHandle> Handle, IDetailChildrenBuilder& Builder, IPropertyTypeCustomizationUtils& Utils)
{
	Builder.AddCustomBuilder(MakeShared<FSoftStateTreeParametersDetails>(Handle, Utilities));
}

void FCharacterStateTreeReferenceCustomization::OnTreeChanged()
{
	ReferenceHandle->NotifyPreChange();
	ReferenceHandle->EnumerateRawData([](void* Raw, int32, int32)
	{
		if (auto* Reference = static_cast<FRPGStateTreeReference*>(Raw))
		{
			Reference->Parameters.Reset();
			Reference->PropertyOverrides.Reset();
		}
		return true;
	});
	SyncParameters();
	ReferenceHandle->NotifyPostChange(EPropertyChangeType::ValueSet);
	ReferenceHandle->NotifyFinishedChangingProperties();
	if (Utilities) { Utilities->RequestForceRefresh(); }
}

void FCharacterStateTreeReferenceCustomization::OnTreeCompiled(const UStateTree& Tree)
{
	SyncParameters(&Tree);
	if (Utilities) { Utilities->RequestForceRefresh(); }
}

void FCharacterStateTreeReferenceCustomization::SyncParameters(const UStateTree* CompiledTree)
{
	if (GIsTransacting || !ReferenceHandle.IsValid() || !ReferenceHandle->IsValidHandle()) { return; }
	bool bChanged = false;
	ReferenceHandle->EnumerateRawData([CompiledTree, &bChanged](void* Raw, int32, int32)
	{
		if (auto* Reference = static_cast<FRPGStateTreeReference*>(Raw))
		{
			if (CompiledTree && Reference->StateTree.Get() != CompiledTree) { return true; }
			if (const UStateTree* Tree = Reference->StateTree.LoadSynchronous())
			{
				const FInstancedPropertyBag Previous = Reference->Parameters;
				TArray<FString> Changes;
				Reference->SyncParameters(*Tree, Changes);
				bChanged |= !FInstancedPropertyBag::StaticStruct()->CompareScriptStruct(&Previous, &Reference->Parameters, 0) || !Changes.IsEmpty();
				for (const FString& Change : Changes) { UE_LOG(LogTemp, Warning, TEXT("Character StateTree: %s"), *Change); }
			}
		}
		return true;
	});
	if (bChanged && Utilities) { Utilities->RequestForceRefresh(); }
}
