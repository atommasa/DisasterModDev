// Copyright Ironic Studio. All Rights Reserved.

#include "CharacterAppearanceCustomization.h"
#include "IPropertyUtilities.h"
#include "DetailWidgetRow.h"
#include "IDetailPropertyRow.h"
#include "Engine/SkeletalMesh.h"
#include "Animation/Skeleton.h"
#include "Engine/SkeletalMeshSocket.h"
#include "Framework/MultiBox/MultiBoxBuilder.h"
#include "Widgets/Input/SComboButton.h"
#include "Widgets/Text/STextBlock.h"

namespace CharacterAppearanceEditor
{
	UCharacterAppearanceAsset* GetAsset(const TSharedRef<IPropertyHandle>& Handle)
	{
		TArray<UObject*> Objects;
		Handle->GetOuterObjects(Objects);
		return Objects.Num() == 1 ? Cast<UCharacterAppearanceAsset>(Objects[0]) : nullptr;
	}

	USkeletalMesh* FindMesh(TSharedPtr<IPropertyHandle> Handle)
	{
		while (Handle.IsValid())
		{
			TSharedPtr<IPropertyHandle> Mesh = Handle->GetChildHandle(TEXT("Mesh"));
			if (Mesh.IsValid())
			{
				FString Path;
				if (Mesh->GetValueAsFormattedString(Path) == FPropertyAccess::Success)
				{
					if (USkeletalMesh* Result = Cast<USkeletalMesh>(FSoftObjectPath(Path).TryLoad())) { return Result; }
				}
			}
			Handle = Handle->GetParentHandle();
		}
		return nullptr;
	}

	USkeletalMesh* GetSourceMesh(const TSharedRef<IPropertyHandle>& Struct, bool bSocket)
	{
		UCharacterAppearanceAsset* Asset = GetAsset(Struct);
		if (!Asset) { return nullptr; }
		if (bSocket)
		{
			const auto ParentHandle = Struct->GetChildHandle(TEXT("ParentSlot"));
			TArray<void*> Values;
			if (ParentHandle) { ParentHandle->AccessRawData(Values); }
			if (Values.Num() == 1 && Values[0])
			{
				const FGameplayTag Slot = *static_cast<FGameplayTag*>(Values[0]);
				if (Slot.IsValid())
				{
					for (const auto& Part : Asset->Parts) { if (Part.SlotTag == Slot) { return Part.Mesh.LoadSynchronous(); } }
					return nullptr;
				}
			}
		}
		else if (USkeletalMesh* Mesh = FindMesh(Struct->GetParentHandle())) { return Mesh; }
		return Asset->MainMesh.LoadSynchronous();
	}

	TSharedRef<SWidget> NamePicker(const TSharedRef<IPropertyHandle>& Name, const TSharedRef<IPropertyHandle>& Struct, bool bSocket)
	{
		return SNew(SComboButton)
			.OnGetMenuContent_Lambda([Name, Struct, bSocket]()
			{
				TArray<FName> Options;
				if (bSocket) { Options.Add(NAME_None); }
				if (USkeletalMesh* Mesh = GetSourceMesh(Struct, bSocket))
				{
					if (bSocket)
					{
						for (int32 Index = 0; Index < Mesh->GetRefSkeleton().GetNum(); ++Index) { Options.AddUnique(Mesh->GetRefSkeleton().GetBoneName(Index)); }
						for (const USkeletalMeshSocket* Socket : Mesh->GetActiveSocketList()) { if (Socket) { Options.AddUnique(Socket->SocketName); } }
					}
					else { for (const FSkeletalMaterial& Material : Mesh->GetMaterials()) { Options.AddUnique(Material.MaterialSlotName); } }
				}
				FMenuBuilder Menu(true, nullptr);
				for (const FName Option : Options)
				{
					Menu.AddMenuEntry(FText::FromName(Option), FText(), FSlateIcon(), FUIAction(FExecuteAction::CreateLambda([Name, Option]()
					{
						Name->SetValue(Option);
					})));
				}
				return Menu.MakeWidget();
			})
			.ButtonContent()
			[
				SNew(STextBlock).Text_Lambda([Name]() { FName Value; Name->GetValue(Value); return FText::FromName(Value); })
			];
	}

	TSharedRef<SWidget> MeshPicker(const TSharedRef<IPropertyHandle>& Mesh, const TSharedRef<IPropertyHandle>& Context,
		const TSharedPtr<IPropertyUtilities>& Utilities, bool bPart)
	{
		return SNew(SObjectPropertyEntryBox)
			.PropertyHandle(Mesh).AllowedClass(USkeletalMesh::StaticClass())
			.OnShouldFilterAsset_Lambda([Context, bPart](const FAssetData& Candidate)
			{
				UCharacterAppearanceAsset* Asset = GetAsset(Context);
				if (!Asset) { return false; }
				const USkeleton* Expected = Asset->ExpectedSkeleton.LoadSynchronous();
				if (bPart && !Expected)
				{
					if (const USkeletalMesh* Main = Asset->MainMesh.LoadSynchronous()) { Expected = Main->GetSkeleton(); }
				}
				if (!Expected) { return false; }
				FString SkeletonTag;
				Candidate.GetTagValue(TEXT("Skeleton"), SkeletonTag);
				return !SkeletonTag.Contains(Expected->GetPathName());
			})
			.OnObjectChanged_Lambda([Utilities](const FAssetData&) { if (Utilities) { Utilities->RequestForceRefresh(); } });
	}
}

void FCharacterAppearanceCustomization::CustomizeDetails(IDetailLayoutBuilder& DetailBuilder)
{
	FRPGPrimaryAssetCustomization<UCharacterAppearanceAsset>::CustomizeDetails(DetailBuilder);
	const auto Mesh = DetailBuilder.GetProperty(GET_MEMBER_NAME_CHECKED(UCharacterAppearanceAsset, MainMesh));
	DetailBuilder.EditDefaultProperty(Mesh)->CustomWidget().NameContent()[Mesh->CreatePropertyNameWidget()]
		.ValueContent().MinDesiredWidth(250.f)
		[CharacterAppearanceEditor::MeshPicker(Mesh, Mesh, DetailBuilder.GetPropertyUtilities(), false)];
	DetailBuilder.EditCategory(TEXT("Appearance")).AddCustomRow(FText::FromString(TEXT("Validation")))
		.WholeRowContent()[SNew(STextBlock).AutoWrapText(true)
		.Text(FText::FromString(TEXT("Use Asset Actions > Validate Assets to check skeletons, occupied slots, materials and attachment sockets. ")
			TEXT("Clothing changes preserve the character's animation setup.")))];
}

void FCharacterAppearanceStructCustomization::CustomizeHeader(
	TSharedRef<IPropertyHandle> Handle, FDetailWidgetRow& Row, IPropertyTypeCustomizationUtils& Utils)
{
	Row.NameContent()[Handle->CreatePropertyNameWidget()].ValueContent()[Handle->CreatePropertyValueWidget()];
}

void FCharacterAppearanceStructCustomization::CustomizeChildren(
	TSharedRef<IPropertyHandle> Handle, IDetailChildrenBuilder& Builder, IPropertyTypeCustomizationUtils& Utils)
{
	uint32 Count = 0;
	Handle->GetNumChildren(Count);
	for (uint32 Index = 0; Index < Count; ++Index)
	{
		const auto Child = Handle->GetChildHandle(Index);
		if (!Child || !Child->GetProperty()->HasAnyPropertyFlags(CPF_Edit)) { continue; }
		const FName Name = Child->GetProperty()->GetFName();
		IDetailPropertyRow& Row = Builder.AddProperty(Child.ToSharedRef());
		if (Name == TEXT("MaterialSlotName") || Name == TEXT("SocketName"))
		{
			Row.CustomWidget().NameContent()[Child->CreatePropertyNameWidget()].ValueContent().MinDesiredWidth(200.f)
			[CharacterAppearanceEditor::NamePicker(Child.ToSharedRef(), Handle, Name == TEXT("SocketName"))];
		}
		else if (Name == TEXT("Mesh") && Handle->GetProperty()->GetCPPType() == TEXT("FCharacterAppearancePart"))
		{
			Row.CustomWidget().NameContent()[Child->CreatePropertyNameWidget()].ValueContent().MinDesiredWidth(250.f)
			[CharacterAppearanceEditor::MeshPicker(Child.ToSharedRef(), Handle, Utils.GetPropertyUtilities(), true)];
		}
	}
}
