// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS

#include "Characters/CharacterAppearanceAsset.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "IDetailTreeNode.h"
#include "IPropertyRowGenerator.h"
#include "PropertyEditorModule.h"
#include "PropertyHandle.h"
#include "Editor.h"
#include "Misc/AutomationTest.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SButton.h"

namespace AppearanceMaterialAuthoring
{
	TSharedPtr<IDetailTreeNode> FindNode(const TArray<TSharedRef<IDetailTreeNode>>& Nodes, FName Name, FString Path = {})
	{
		for (const auto& Node : Nodes)
		{
			const auto Handle = Node->CreatePropertyHandle();
			if (Node->GetNodeName() == Name && (Path.IsEmpty() || (Handle && Handle->GeneratePathToProperty().Contains(Path)))) { return Node; }
			TArray<TSharedRef<IDetailTreeNode>> Children;
			Node->GetChildren(Children, true);
			if (auto Result = FindNode(Children, Name, Path)) { return Result; }
		}
		return nullptr;
	}

	TSharedPtr<SCheckBox> FindCheckBox(TSharedPtr<SWidget> Widget)
	{
		if (!Widget) { return nullptr; }
		if (Widget->GetType() == TEXT("SCheckBox")) { return StaticCastSharedPtr<SCheckBox>(Widget); }
		FChildren* Children = Widget->GetChildren();
		for (int32 Index = 0; Children && Index < Children->Num(); ++Index)
		{
			if (auto Result = FindCheckBox(Children->GetChildAt(Index))) { return Result; }
		}
		return nullptr;
	}

	struct FState
	{
		TStrongObjectPtr<UMaterial> Base{ NewObject<UMaterial>() };
		TStrongObjectPtr<UMaterialInstanceConstant> Source{ NewObject<UMaterialInstanceConstant>() };
		TStrongObjectPtr<UMaterial> Other{ NewObject<UMaterial>() };
		TStrongObjectPtr<UCharacterAppearanceAsset> Asset{ NewObject<UCharacterAppearanceAsset>(GetTransientPackage(), NAME_None, RF_Transactional) };
		TSharedPtr<IPropertyRowGenerator> Rows;
		int32 Phase = 0;
		double Started = FPlatformTime::Seconds();

		FState()
		{
			auto* Scalar = NewObject<UMaterialExpressionScalarParameter>(Base.Get());
			Scalar->ParameterName = TEXT("FabricRoughness");
			Scalar->DefaultValue = 0.1f;
			auto* Vector = NewObject<UMaterialExpressionVectorParameter>(Base.Get());
			Vector->ParameterName = TEXT("FabricTint");
			Base->GetExpressionCollection().AddExpression(Scalar);
			Base->GetExpressionCollection().AddExpression(Vector);
			Base->UpdateCachedExpressionData();
			Source->SetParentEditorOnly(Base.Get());
			Source->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(TEXT("FabricRoughness")), 0.45f);
			auto* OtherScalar = NewObject<UMaterialExpressionScalarParameter>(Other.Get());
			OtherScalar->ParameterName = TEXT("OtherRoughness");
			Other->GetExpressionCollection().AddExpression(OtherScalar);
			Other->UpdateCachedExpressionData();
			Asset->MaterialOverrides.AddDefaulted_GetRef().Material = Source.Get();
			auto& Module = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
			Rows = Module.CreatePropertyRowGenerator(FPropertyRowGeneratorArgs());
			Rows->SetObjects({ Asset.Get() });
		}
	};
}
using namespace AppearanceMaterialAuthoring;

DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FEditAppearanceMaterial, TSharedPtr<FState>, State, FAutomationTestBase*, Test);
bool FEditAppearanceMaterial::Update()
{
	if (FPlatformTime::Seconds() - State->Started > 15) { Test->AddError(TEXT("Material parameter Details refresh timed out.")); return true; }
	auto& Entry = State->Asset->MaterialOverrides[0];
	if (State->Phase == 0)
	{
		const auto Scalar = FindNode(State->Rows->GetRootTreeNodes(), TEXT("MaterialParameter_Scalar_FabricRoughness"));
		const auto Vector = FindNode(State->Rows->GetRootTreeNodes(), TEXT("MaterialParameter_Vector_FabricTint"));
		if (!Test->TestTrue(TEXT("Inherited scalar and vector parameters appear without authoring any entries"),
			Scalar.IsValid() && Vector.IsValid())) { return true; }
		Test->TestEqual(TEXT("Opening Details does not serialize inherited defaults"), Entry.Parameters.ScalarParameters.Num(), 0);
		const auto CheckBox = FindCheckBox(Scalar->CreateNodeWidgets().NameWidget);
		if (!Test->TestTrue(TEXT("Published parameters have an override checkbox"), CheckBox.IsValid())) { return true; }
		CheckBox->ToggleCheckedState();
		if (!Test->TestEqual(TEXT("Enabling an override writes one appearance entry"), Entry.Parameters.ScalarParameters.Num(), 1)) { return true; }
		Test->TestEqual(TEXT("The new override starts from the MI value, not the base material default"),
			Entry.Parameters.ScalarParameters[0].Value, 0.45f);
		State->Phase = 1;
		return false;
	}
	if (State->Phase == 1)
	{
		const auto ValueNode = FindNode(State->Rows->GetRootTreeNodes(), TEXT("Value"), TEXT("ScalarParameters"));
		if (!ValueNode) { return false; }
		const auto Value = ValueNode->CreatePropertyHandle();
		Test->TestEqual(TEXT("The generated parameter row edits the appearance"), Value->SetValue(0.9f), FPropertyAccess::Success);
		Test->TestEqual(TEXT("Only the appearance value changes"), Entry.Parameters.ScalarParameters[0].Value, 0.9f);
		float SourceValue = 0.f;
		State->Source->GetScalarParameterValue(TEXT("FabricRoughness"), SourceValue);
		Test->TestEqual(TEXT("The shared source MI is unchanged"), SourceValue, 0.45f);
		Test->TestTrue(TEXT("Parameter edits support Undo"), GEditor->UndoTransaction());
		Test->TestEqual(TEXT("Undo restores the previous appearance value"),
			State->Asset->MaterialOverrides[0].Parameters.ScalarParameters[0].Value, 0.45f);
		Test->TestTrue(TEXT("Parameter edits support Redo"), GEditor->RedoTransaction());
		Test->TestEqual(TEXT("Redo restores the new appearance value"), State->Asset->MaterialOverrides[0].Parameters.ScalarParameters[0].Value, 0.9f);
		const auto CheckBox = FindCheckBox(ValueNode->CreateNodeWidgets().NameWidget);
		if (!Test->TestTrue(TEXT("The explicit override can return to inheritance"), CheckBox.IsValid())) { return true; }
		CheckBox->ToggleCheckedState();
		Test->TestEqual(TEXT("Disabling the override removes its saved entry"), State->Asset->MaterialOverrides[0].Parameters.ScalarParameters.Num(), 0);
		State->Phase = 2;
		return false;
	}
	if (State->Phase == 2)
	{
		const auto Scalar = FindNode(State->Rows->GetRootTreeNodes(), TEXT("MaterialParameter_Scalar_FabricRoughness"));
		if (!Scalar) { return false; }
		Test->TestTrue(TEXT("The live panel rebuilt back to an inherited parameter row"), Scalar.IsValid());
		FindCheckBox(Scalar->CreateNodeWidgets().NameWidget)->ToggleCheckedState();
		const auto Material = FindNode(State->Rows->GetRootTreeNodes(), TEXT("Material"), TEXT("MaterialOverrides"));
		if (!Test->TestTrue(TEXT("The source material is editable"), Material.IsValid())) { return true; }
		Material->CreatePropertyHandle()->SetValue(static_cast<UObject*>(State->Other.Get()));
		State->Phase = 3;
		return false;
	}
	const auto Other = FindNode(State->Rows->GetRootTreeNodes(), TEXT("MaterialParameter_Scalar_OtherRoughness"));
	const auto Stale = FindNode(State->Rows->GetRootTreeNodes(), TEXT("Unavailable_Scalar_FabricRoughness"));
	if (!Other || !Stale) { return false; }
	Test->TestTrue(TEXT("Changing materials lists the new source's parameters"), Other.IsValid());
	Test->TestTrue(TEXT("Old explicit values remain visible as unavailable overrides"), Stale.IsValid());
	TSharedPtr<SWidget> Widget = Stale->CreateNodeWidgets().ValueWidget;
	TSharedPtr<SButton> Remove;
	TFunction<void(TSharedPtr<SWidget>)> FindButton = [&](TSharedPtr<SWidget> Item)
	{
		if (!Item || Remove) { return; }
		if (Item->GetType() == TEXT("SButton")) { Remove = StaticCastSharedPtr<SButton>(Item); return; }
		FChildren* Children = Item->GetChildren();
		for (int32 Index = 0; Children && Index < Children->Num(); ++Index) { FindButton(Children->GetChildAt(Index)); }
	};
	FindButton(Widget);
	if (!Test->TestTrue(TEXT("An unavailable override has a removal action"), Remove.IsValid())) { return true; }
	Remove->SimulateClick();
	Test->TestEqual(TEXT("Removing an unavailable override clears its saved entry"),
		State->Asset->MaterialOverrides[0].Parameters.ScalarParameters.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAppearanceMaterialAuthoring, "IronicRPG.Appearance.Editor.MaterialParametersAndUndo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAppearanceMaterialAuthoring::RunTest(const FString& Parameters)
{
	ADD_LATENT_AUTOMATION_COMMAND(FEditAppearanceMaterial(MakeShared<FState>(), this));
	return true;
}
#endif
