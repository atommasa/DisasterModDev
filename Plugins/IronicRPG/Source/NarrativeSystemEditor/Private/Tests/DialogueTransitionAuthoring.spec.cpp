// Copyright Ironic Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS

#include "Transitions/DialogueTransitionStyle.h"
#include "Nodes/NarrativeFadeNodeInfo.h"
#include "Materials/Material.h"
#include "Materials/MaterialInstanceConstant.h"
#include "Materials/MaterialExpressionScalarParameter.h"
#include "Materials/MaterialExpressionVectorParameter.h"
#include "Materials/MaterialExpressionTextureSampleParameter2D.h"
#include "Engine/Texture2D.h"
#include "IDetailTreeNode.h"
#include "IPropertyRowGenerator.h"
#include "PropertyEditorModule.h"
#include "PropertyHandle.h"
#include "Editor.h"
#include "Misc/AutomationTest.h"
#include "UObject/StrongObjectPtr.h"
#include "Widgets/Input/SCheckBox.h"
#include "Widgets/Input/SButton.h"

namespace DialogueTransitionAuthoring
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

	template<typename WidgetType>
	TSharedPtr<WidgetType> FindWidget(TSharedPtr<SWidget> Widget, FName Type)
	{
		if (!Widget) { return nullptr; }
		if (Widget->GetType() == Type) { return StaticCastSharedPtr<WidgetType>(Widget); }
		FChildren* Children = Widget->GetChildren();
		for (int32 Index = 0; Children && Index < Children->Num(); ++Index)
		{
			if (auto Result = FindWidget<WidgetType>(Children->GetChildAt(Index), Type)) { return Result; }
		}
		return nullptr;
	}

	struct FState
	{
		TStrongObjectPtr<UMaterial> Base{ NewObject<UMaterial>() };
		TStrongObjectPtr<UMaterialInstanceConstant> Source{ NewObject<UMaterialInstanceConstant>() };
		TStrongObjectPtr<UMaterial> Other{ NewObject<UMaterial>() };
		TStrongObjectPtr<UTexture2D> Texture{ UTexture2D::CreateTransient(1, 1) };
		TStrongObjectPtr<UDialogueTransitionStyle> Style{ NewObject<UDialogueTransitionStyle>(GetTransientPackage(), NAME_None, RF_Transactional) };
		TStrongObjectPtr<UDialogueTransitionStyle> EmptyStyle{ NewObject<UDialogueTransitionStyle>() };
		TStrongObjectPtr<UNarrativeFadeNodeInfo> Node{ NewObject<UNarrativeFadeNodeInfo>(GetTransientPackage(), NAME_None, RF_Transactional) };
		TSharedPtr<IPropertyRowGenerator> Rows;
		int32 Phase = 0;
		double Started = FPlatformTime::Seconds();

		FState()
		{
			Base->MaterialDomain = MD_UI;
			auto* Coverage = NewObject<UMaterialExpressionScalarParameter>(Base.Get());
			Coverage->ParameterName = TEXT("Coverage");
			auto* Edge = NewObject<UMaterialExpressionScalarParameter>(Base.Get());
			Edge->ParameterName = TEXT("Edge");
			Edge->DefaultValue = 0.1f;
			auto* Tint = NewObject<UMaterialExpressionVectorParameter>(Base.Get());
			Tint->ParameterName = TEXT("Tint");
			auto* Mask = NewObject<UMaterialExpressionTextureSampleParameter2D>(Base.Get());
			Mask->ParameterName = TEXT("Mask");
			Mask->Texture = Texture.Get();
			Base->GetExpressionCollection().Expressions = { Coverage, Edge, Tint, Mask };
			Base->UpdateCachedExpressionData();
			Source->SetParentEditorOnly(Base.Get());
			Source->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Edge")), 0.45f);
			auto* OtherEdge = NewObject<UMaterialExpressionScalarParameter>(Other.Get());
			OtherEdge->ParameterName = TEXT("OtherEdge");
			Other->GetExpressionCollection().AddExpression(OtherEdge);
			Other->UpdateCachedExpressionData();
			Style->Appearance.Material = Source.Get();
			Node->StyleOverride = Style.Get();
			auto& Module = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
			Rows = Module.CreatePropertyRowGenerator(FPropertyRowGeneratorArgs());
			Rows->SetObjects({ Style.Get() });
		}

		TSharedPtr<IDetailTreeNode> Find(FName Name, FString Path = {}) const { return FindNode(Rows->GetRootTreeNodes(), Name, Path); }
	};
}

DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FEditDialogueTransition, TSharedPtr<DialogueTransitionAuthoring::FState>, State,
	FAutomationTestBase*, Test);
bool FEditDialogueTransition::Update()
{
	using namespace DialogueTransitionAuthoring;
	if (FPlatformTime::Seconds() - State->Started > 20)
	{
		Test->AddError(FString::Printf(TEXT("Transition parameter Details timed out in phase %d."), State->Phase));
		return true;
	}
	if (State->Phase == 0)
	{
		const auto Scalar = State->Find(TEXT("MaterialParameter_Scalar_Edge"));
		const auto Vector = State->Find(TEXT("MaterialParameter_Vector_Tint"));
		const auto Texture = State->Find(TEXT("MaterialParameter_Texture_Mask"));
		if (!Test->TestTrue(TEXT("Source scalar, vector and texture parameters appear without entries"), Scalar && Vector && Texture)) { return true; }
		Test->TestEqual(TEXT("Opening Details does not serialize inherited parameters"), State->Style->Appearance.Parameters.ScalarParameters.Num(), 0);
		const auto Coverage = State->Find(TEXT("MaterialParameter_Scalar_Coverage"));
		if (!Test->TestTrue(TEXT("Coverage is listed as an ordinary material parameter"), Coverage.IsValid())) { return true; }
		Test->TestTrue(TEXT("Coverage can be overridden like any other parameter"),
			FindWidget<SCheckBox>(Coverage->CreateNodeWidgets().NameWidget, TEXT("SCheckBox")).IsValid());
		const auto Check = FindWidget<SCheckBox>(Scalar->CreateNodeWidgets().NameWidget, TEXT("SCheckBox"));
		if (!Test->TestTrue(TEXT("Inherited parameters provide an override checkbox"), Check.IsValid())) { return true; }
		Check->ToggleCheckedState();
		auto& Parameters = State->Style->Appearance.Parameters;
		if (!Test->TestEqual(TEXT("Enabling saves exactly one override"), Parameters.ScalarParameters.Num(), 1)) { return true; }
		Test->TestEqual(TEXT("Override initial value comes from MI instead of base material"), Parameters.ScalarParameters[0].Value, 0.45f);
		Test->TestTrue(TEXT("Checkbox supports one-step Undo"), GEditor->UndoTransaction());
		Test->TestEqual(TEXT("Undo removes the checkbox entry"), Parameters.ScalarParameters.Num(), 0);
		Test->TestTrue(TEXT("Checkbox supports one-step Redo"), GEditor->RedoTransaction());
		Test->TestEqual(TEXT("Redo restores the checkbox entry"), Parameters.ScalarParameters.Num(), 1);
		State->Phase = 1;
		return false;
	}
	if (State->Phase == 1)
	{
		const auto Value = State->Find(TEXT("Value"), TEXT("ScalarParameters"));
		if (!Value) { return false; }
		Test->TestEqual(TEXT("Native value editor writes only the style"), Value->CreatePropertyHandle()->SetValue(0.9f), FPropertyAccess::Success);
		Test->TestTrue(TEXT("Parameter edit supports Undo"), GEditor->UndoTransaction());
		Test->TestEqual(TEXT("Undo restores inherited initial value"), State->Style->Appearance.Parameters.ScalarParameters[0].Value, 0.45f);
		Test->TestTrue(TEXT("Parameter edit supports Redo"), GEditor->RedoTransaction());
		float Source = 0;
		State->Source->GetScalarParameterValue(FMaterialParameterInfo(TEXT("Edge")), Source);
		Test->TestEqual(TEXT("Shared source MI is unchanged"), Source, 0.45f);
		FindWidget<SCheckBox>(Value->CreateNodeWidgets().NameWidget, TEXT("SCheckBox"))->ToggleCheckedState();
		Test->TestEqual(TEXT("Unchecking removes the serialized value"), State->Style->Appearance.Parameters.ScalarParameters.Num(), 0);
		State->Source->SetScalarParameterValueEditorOnly(FMaterialParameterInfo(TEXT("Edge")), 0.6f);
		State->Phase = 2;
		return false;
	}
	if (State->Phase == 2)
	{
		const auto Scalar = State->Find(TEXT("MaterialParameter_Scalar_Edge"));
		if (!Scalar) { return false; }
		FindWidget<SCheckBox>(Scalar->CreateNodeWidgets().NameWidget, TEXT("SCheckBox"))->ToggleCheckedState();
		Test->TestEqual(TEXT("Returning to inheritance observes the current MI value"),
			State->Style->Appearance.Parameters.ScalarParameters[0].Value, 0.6f);
		State->Find(TEXT("Material"))->CreatePropertyHandle()->SetValue(static_cast<UObject*>(State->Other.Get()));
		State->Phase = 3;
		return false;
	}
	if (State->Phase == 3)
	{
		const auto Available = State->Find(TEXT("MaterialParameter_Scalar_OtherEdge"));
		const auto Stale = State->Find(TEXT("Unavailable_Scalar_Edge"));
		if (!Available || !Stale) { return false; }
		Test->TestEqual(TEXT("Changing material preserves unavailable overrides for review"),
			State->Style->Appearance.Parameters.ScalarParameters.Num(), 1);
		const auto Remove = FindWidget<SButton>(Stale->CreateNodeWidgets().ValueWidget, TEXT("SButton"));
		if (!Test->TestTrue(TEXT("Unavailable parameters provide an explicit removal button"), Remove.IsValid())) { return true; }
		Remove->SimulateClick();
		Test->TestEqual(TEXT("Removal clears only the stale override"), State->Style->Appearance.Parameters.ScalarParameters.Num(), 0);
		State->Find(TEXT("Material"))->CreatePropertyHandle()->SetValue(static_cast<UObject*>(State->Source.Get()));
		State->Phase = 4;
		return false;
	}
	if (State->Phase == 4)
	{
		if (!State->Find(TEXT("MaterialParameter_Scalar_Edge"))) { return false; }
		State->Style->Appearance.Parameters.ScalarParameters.Add({ FMaterialParameterInfo(TEXT("Edge")), 0.8f });
		State->Rows->SetObjects({ State->Node.Get() });
		State->Phase = 5;
		return false;
	}
	if (State->Phase == 5)
	{
		const auto Scalar = State->Find(TEXT("MaterialParameter_Scalar_Edge"));
		const auto Texture = State->Find(TEXT("MaterialParameter_Texture_Mask"));
		if (!Scalar || !Texture) { return false; }
		Test->TestEqual(TEXT("Opening a node does not copy style defaults"), State->Node->ParameterOverrides.ScalarParameters.Num(), 0);
		FindWidget<SCheckBox>(Scalar->CreateNodeWidgets().NameWidget, TEXT("SCheckBox"))->ToggleCheckedState();
		if (!Test->TestEqual(TEXT("Node stores its own independent entry"), State->Node->ParameterOverrides.ScalarParameters.Num(), 1)) { return true; }
		Test->TestEqual(TEXT("Node checkbox starts from style override rather than MI"), State->Node->ParameterOverrides.ScalarParameters[0].Value, 0.8f);
		FindWidget<SCheckBox>(Texture->CreateNodeWidgets().NameWidget, TEXT("SCheckBox"))->ToggleCheckedState();
		Test->TestTrue(TEXT("Texture checkbox inherits the actual source texture"),
			State->Node->ParameterOverrides.TextureParameters.Num() == 1 && State->Node->ParameterOverrides.TextureParameters[0].Value.Get() ==
				State->Texture.Get());
		State->Phase = 6;
		return false;
	}
	if (State->Phase == 6)
	{
		const auto Value = State->Find(TEXT("Value"), TEXT("ScalarParameters"));
		if (!Value) { return false; }
		Value->CreatePropertyHandle()->SetValue(0.95f);
		Test->TestEqual(TEXT("Node editing does not modify style data"), State->Style->Appearance.Parameters.ScalarParameters[0].Value, 0.8f);
		State->Find(TEXT("StyleOverride"))->CreatePropertyHandle()->SetValue(static_cast<UObject*>(State->EmptyStyle.Get()));
		State->Phase = 7;
		return false;
	}
	if (State->Phase == 7)
	{
		if (State->Find(TEXT("MaterialParameter_Scalar_Coverage"))) { return false; }
		Test->TestTrue(TEXT("An unknown component material permits explicit entries"), State->Find(TEXT("ScalarParameters")).IsValid());
		Test->TestEqual(TEXT("Switching styles preserves authored values"), State->Node->ParameterOverrides.ScalarParameters[0].Value, 0.95f);
		State->Find(TEXT("StyleOverride"))->CreatePropertyHandle()->SetValue(static_cast<UObject*>(State->Style.Get()));
		State->Phase = 8;
		return false;
	}
	const auto Value = State->Find(TEXT("Value"), TEXT("ScalarParameters"));
	if (!Value || !State->Find(TEXT("MaterialParameter_Scalar_Coverage"))) { return false; }
	Test->TestEqual(TEXT("Restoring a style rebuilds the override value editor"), State->Node->ParameterOverrides.ScalarParameters[0].Value, 0.95f);
	FindWidget<SCheckBox>(Value->CreateNodeWidgets().NameWidget, TEXT("SCheckBox"))->ToggleCheckedState();
	Test->TestEqual(TEXT("Node can return to inheriting the style"), State->Node->ParameterOverrides.ScalarParameters.Num(), 0);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FDialogueTransitionAuthoringTest, "IronicRPG.Narrative.Editor.TransitionMaterialParametersAndUndo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FDialogueTransitionAuthoringTest::RunTest(const FString&)
{
	ADD_LATENT_AUTOMATION_COMMAND(FEditDialogueTransition(MakeShared<DialogueTransitionAuthoring::FState>(), this));
	return true;
}

#endif
