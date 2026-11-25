// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS

#include "Assets/CharacterAssetCustomization.h"
#include "IDetailTreeNode.h"
#include "IPropertyRowGenerator.h"
#include "PropertyEditorModule.h"
#include "Materials/Material.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Misc/AutomationTest.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

namespace CharacterModelPreviewTests
{
	TSharedPtr<SCapsuleEditorViewport> FindViewport(const TSharedPtr<SWidget>& Widget)
	{
		if (!Widget) { return nullptr; }
		if (Widget->GetType() == TEXT("SCapsuleEditorViewport")) { return StaticCastSharedPtr<SCapsuleEditorViewport>(Widget); }
		FChildren* Children = Widget->GetChildren();
		for (int32 Index = 0; Children && Index < Children->Num(); ++Index)
		{
			if (auto Result = FindViewport(Children->GetChildAt(Index))) { return Result; }
		}
		return nullptr;
	}

	TSharedPtr<SCapsuleEditorViewport> FindViewport(const TArray<TSharedRef<IDetailTreeNode>>& Nodes)
	{
		for (const auto& Node : Nodes)
		{
			const auto Widgets = Node->CreateNodeWidgets();
			if (auto Result = FindViewport(Widgets.ValueWidget)) { return Result; }
			if (auto Result = FindViewport(Widgets.WholeRowWidget)) { return Result; }
			TArray<TSharedRef<IDetailTreeNode>> Children;
			Node->GetChildren(Children, true);
			if (auto Result = FindViewport(Children)) { return Result; }
		}
		return nullptr;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharacterAppearancePreviewMaterials, "IronicRPG.Appearance.Editor.CharacterPreviewMaterialOverrides",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharacterAppearancePreviewMaterials::RunTest(const FString& Parameters)
{
	TStrongObjectPtr<UCharacterAsset> Character(NewObject<UCharacterAsset>());
	TStrongObjectPtr<UCharacterAppearanceAsset> Appearance(NewObject<UCharacterAppearanceAsset>());
	TStrongObjectPtr<UMaterial> Base(NewObject<UMaterial>());
	TStrongObjectPtr<UMaterialInstanceConstant> Source(NewObject<UMaterialInstanceConstant>());
	auto* Scalar = NewObject<UMaterialExpressionScalarParameter>(Base.Get());
	Scalar->ParameterName = TEXT("PreviewRoughness");
	Scalar->DefaultValue = 0.2f;
	Base->GetExpressionCollection().AddExpression(Scalar);
	Base->UpdateCachedExpressionData();
	Source->SetParentEditorOnly(Base.Get());
	Appearance->MainMesh = LoadObject<USkeletalMesh>(nullptr, TEXT("/Game/Characters/Mannequins/Meshes/SKM_Quinn.SKM_Quinn"));
	auto& Material = Appearance->MaterialOverrides.AddDefaulted_GetRef();
	Material.MaterialSlotName = Appearance->MainMesh->GetMaterials()[0].MaterialSlotName;
	Material.Material = Source.Get();
	Material.Parameters.ScalarParameters.Add({ FMaterialParameterInfo(TEXT("PreviewRoughness")), 0.85f });
	*FindFProperty<FSoftObjectProperty>(UCharacterAsset::StaticClass(), TEXT("DefaultAppearance"))->
		ContainerPtrToValuePtr<TSoftObjectPtr<UCharacterAppearanceAsset>>(Character.Get()) = Appearance.Get();
	FString ValidationError;
	TestTrue(TEXT("The authored preset is valid before preview application"), Appearance->ValidateLoadedResources(ValidationError));
	auto& Module = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
	const auto Rows = Module.CreatePropertyRowGenerator(FPropertyRowGeneratorArgs());
	Rows->SetObjects({ Character.Get() });
	const auto Viewport = CharacterModelPreviewTests::FindViewport(Rows->GetRootTreeNodes());
	if (!TestTrue(TEXT("The actual character Details contains its preview viewport"), Viewport.IsValid())) { return false; }
	USkeletalMeshComponent* Mesh = Viewport->GetPreviewMeshComponent();
	if (!TestNotNull(TEXT("The actual viewport has a model"), Mesh)) { return false; }
	auto* MID = Cast<UMaterialInstanceDynamic>(Mesh->GetMaterial(Mesh->GetMaterialIndex(Material.MaterialSlotName)));
	if (!TestNotNull(TEXT("The real character asset preview applies the appearance material override as a MID"), MID)) { return false; }
	float Value = 0.f;
	MID->GetScalarParameterValue(TEXT("PreviewRoughness"), Value);
	TestEqual(TEXT("The real preview displays the appearance's parameter value"), Value, 0.85f);
	Appearance->MaterialOverrides[0].Parameters.ScalarParameters[0].Value = 0.45f;
	FPropertyChangedEvent Change(FindFProperty<FArrayProperty>(UCharacterAppearanceAsset::StaticClass(), TEXT("MaterialOverrides")));
	static_cast<UObject*>(Appearance.Get())->PostEditChangeProperty(Change);
	Viewport->Tick(FGeometry(), 0.0, 0.f);
	MID = Cast<UMaterialInstanceDynamic>(Mesh->GetMaterial(Mesh->GetMaterialIndex(Material.MaterialSlotName)));
	if (TestNotNull(TEXT("Editing the separate Appearance refreshes the real character preview"), MID))
	{
		MID->GetScalarParameterValue(TEXT("PreviewRoughness"), Value);
		TestEqual(TEXT("The refreshed preview displays the changed parameter"), Value, 0.45f);
	}
	Appearance->AssemblyMode = ECharacterAppearanceAssembly::Modular;
	Appearance->bMainMeshVisible = false;
	Appearance->VisualOffset.SetLocation(FVector(4.f, 5.f, 6.f));
	auto& Part = Appearance->Parts.AddDefaulted_GetRef();
	Part.SlotTag = FGameplayTag::RequestGameplayTag(TEXT("Test.Appearance.UpperBody"));
	Part.Mesh = Appearance->MainMesh;
	Part.MaterialOverrides.Add(Appearance->MaterialOverrides[0]);
	auto& Attachment = Appearance->Attachments.AddDefaulted_GetRef();
	Attachment.AttachmentId = TEXT("PreviewAccessory");
	Attachment.ParentSlot = Part.SlotTag;
	Attachment.Mesh = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
	static_cast<UObject*>(Appearance.Get())->PostEditChangeProperty(Change);
	Viewport->Tick(FGeometry(), 0.0, 0.f);
	TestFalse(TEXT("Modular preview respects hidden main mesh"), Mesh->IsVisible());
	FTransform PreviewBase = CastChecked<USkeletalMeshComponent>(Mesh->GetArchetype())->GetRelativeTransform();
	PreviewBase.SetLocation(FVector(0.f, 0.f, -Character->GetDefaultCapsuleHalfHeight()));
	TestTrue(TEXT("Preview applies the authored visual offset"), Mesh->GetRelativeTransform().Equals(Appearance->VisualOffset * PreviewBase));
	TArray<USkeletalMeshComponent*> Meshes;
	Mesh->GetOwner()->GetComponents(Meshes);
	TestEqual(TEXT("The actual viewport assembles the modular part"), Meshes.Num(), 2);
	for (USkeletalMeshComponent* PartMesh : Meshes)
	{
		if (PartMesh == Mesh) { continue; }
		auto* PartMID = Cast<UMaterialInstanceDynamic>(PartMesh->GetMaterial(0));
		if (TestNotNull(TEXT("The preview part has its own material override"), PartMID))
		{
			PartMID->GetScalarParameterValue(TEXT("PreviewRoughness"), Value);
			TestEqual(TEXT("The preview part applies independent parameters"), Value, 0.45f);
		}
	}
	TArray<UStaticMeshComponent*> Accessories;
	Mesh->GetOwner()->GetComponents(Accessories);
	TestEqual(TEXT("The actual viewport assembles accessories"), Accessories.Num(), 1);

	auto* Mode = FindFProperty<FEnumProperty>(UCharacterAsset::StaticClass(), TEXT("ModelMode"));
	Mode->GetUnderlyingProperty()->SetIntPropertyValue(Mode->ContainerPtrToValuePtr<void>(Character.Get()), int64(0));
	auto* Data = FindFProperty<FStructProperty>(UCharacterAsset::StaticClass(), TEXT("DefaultData"))->ContainerPtrToValuePtr<FCharacterSaveData>(Character.Get());
	Data->CharacterMesh = Appearance->MainMesh.Get();
	FPropertyChangedEvent ModeChange(Mode);
	static_cast<UObject*>(Character.Get())->PostEditChangeProperty(ModeChange);
	Viewport->Tick(FGeometry(), 0.0, 0.f);
	TestTrue(TEXT("Simple mode restores the mesh's own material without a stale MID"), Mesh->GetMaterial(0) == Appearance->MainMesh->GetMaterials()[0].MaterialInterface);

	Mesh->GetOwner()->GetComponents(Meshes);
	Mesh->GetOwner()->GetComponents(Accessories);
	TestEqual(TEXT("Simple preview removes generated parts"), Meshes.Num(), 1);
	TestEqual(TEXT("Simple preview removes generated accessories"), Accessories.Num(), 0);
	TestTrue(TEXT("Simple preview restores main visibility"), Mesh->IsVisible());

	return true;
}
#endif
