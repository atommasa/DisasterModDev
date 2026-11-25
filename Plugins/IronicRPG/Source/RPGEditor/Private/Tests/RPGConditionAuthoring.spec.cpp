// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS
#include "Conditions/RPGConditionQuery.h"
#include "Misc/AutomationTest.h"
#include "Engine/Blueprint.h"
#include "Factories/Factory.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "K2Node_FunctionResult.h"
#include "EdGraphSchema_K2.h"
#include "PropertyEditorModule.h"
#include "IDetailsView.h"
#include "IPropertyRowGenerator.h"
#include "IDetailTreeNode.h"
#include "PropertyHandle.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"
#include "Editor.h"
#include "ScopedTransaction.h"

namespace RPGConditionAuthoring
{
	TSharedPtr<IPropertyHandle> Find(const TArray<TSharedRef<IDetailTreeNode>>& Nodes, FName Name)
	{
		for (const auto& Node : Nodes)
		{
			auto Handle = Node->CreatePropertyHandle();
			if (Handle && Handle->GetProperty() && Handle->GetProperty()->GetFName() == Name) { return Handle; }
			TArray<TSharedRef<IDetailTreeNode>> Children; Node->GetChildren(Children, true);
			if (auto Found = Find(Children, Name)) { return Found; }
		}
		return nullptr;
	}
	int32 CountProperties(const TArray<TSharedRef<IDetailTreeNode>>& Nodes, FName PropertyName)
	{
		int32 Count = 0;
		for (const auto& Node : Nodes)
		{
			const auto Handle = Node->CreatePropertyHandle();
			if (Handle && Handle->GetProperty() && Handle->GetProperty()->GetFName() == PropertyName) { ++Count; }
			TArray<TSharedRef<IDetailTreeNode>> Children; Node->GetChildren(Children);
			Count += CountProperties(Children, PropertyName);
		}
		return Count;
	}
	UBlueprint* MakePredicate(UClass* Parent)
	{
		auto* Blueprint = FKismetEditorUtilities::CreateBlueprint(Parent, GetTransientPackage(),
			MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), TEXT("SharedCondition")), BPTYPE_Normal,
			UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass(), TEXT("SharedConditionTest"));
		auto* Graph = FBlueprintEditorUtils::CreateNewGraph(Blueprint, TEXT("ExecuteCondition"), UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
		FBlueprintEditorUtils::AddFunctionGraph<UClass>(Blueprint, Graph, false, Parent);
		for (UEdGraphNode* Node : Graph->Nodes)
		{
			if (auto* Result = Cast<UK2Node_FunctionResult>(Node))
			{ if (auto* Return = Result->FindPin(TEXT("ReturnValue"))) { Return->DefaultValue = TEXT("true"); } }
		}
		FKismetEditorUtilities::CompileBlueprint(Blueprint);
		return Blueprint;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGConditionBlueprintTest, "IronicRPG.RPGEditor.Conditions.SharedBlueprintAndLegacyCompatibility",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRPGConditionBlueprintTest::RunTest(const FString&)
{
	FEditorScriptExecutionGuard AllowBlueprint;
	TStrongObjectPtr<UBlueprint> Blueprint(RPGConditionAuthoring::MakePredicate(URPGCondition::StaticClass()));
	TestEqual(TEXT("New common condition Blueprint compiles"), Blueprint->Status, BS_UpToDate);
	TStrongObjectPtr<URPGCondition> Predicate(NewObject<URPGCondition>(GetTransientPackage(), Blueprint->GeneratedClass));
	FWorldConditionRPGPredicate Row; Row.Condition = Predicate.Get();
	FRPGConditionQuery Query;
	Query.Conditions.AddCondition(FWorldConditionEditable(0, EWorldConditionOperator::Copy, FConstStructView::Make(Row)));
	FString Diagnostic;
	TestTrue(TEXT("Shared BP executes through the official expression"), Query.Evaluate(Blueprint.Get(), nullptr, Diagnostic));
	UClass* Branch = FindObject<UClass>(nullptr, TEXT("/Script/NarrativeSystemRuntime.NarrativeBranchNodeInfo"));
	const auto* Property = Branch ? FindFProperty<FObjectProperty>(Branch, TEXT("Condition")) : nullptr;
	if (TestNotNull(TEXT("Dialogue branch condition field"), Property))
	{ TestEqual(TEXT("Dialogue accepts exactly the common object type"), Property->PropertyClass.Get(), URPGCondition::StaticClass()); }
	UClass* LegacyClass = FindObject<UClass>(nullptr, TEXT("/Script/NarrativeSystemRuntime.NarractiveCondition"));
	if (!TestNotNull(TEXT("Existing Blueprint parent remains available"), LegacyClass)) { return false; }
	TestTrue(TEXT("Legacy conditions also satisfy the shared object type"), LegacyClass->IsChildOf(URPGCondition::StaticClass()));
	TStrongObjectPtr<UBlueprint> Legacy(RPGConditionAuthoring::MakePredicate(LegacyClass));
	TestEqual(TEXT("Old parent Blueprint override still compiles"), Legacy->Status, BS_UpToDate);
	TStrongObjectPtr<URPGCondition> LegacyPredicate(NewObject<URPGCondition>(GetTransientPackage(), Legacy->GeneratedClass));
	bool Result = false;
	TestTrue(TEXT("Old ExecuteCondition override remains callable"), LegacyPredicate->Evaluate(Legacy.Get(), nullptr, Result) && Result);
	Blueprint->ClearFlags(RF_Standalone); Legacy->ClearFlags(RF_Standalone);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGConditionOfficialDetailsTest, "IronicRPG.RPGEditor.Conditions.OfficialDetailsAndUndo",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRPGConditionOfficialDetailsTest::RunTest(const FString&)
{
	UClass* FactoryClass = FindObject<UClass>(nullptr, TEXT("/Script/QuestSystemEditor.QuestBlueprintFactory"));
	UClass* BlueprintClass = FindObject<UClass>(nullptr, TEXT("/Script/QuestSystemRuntime.QuestBlueprint"));
	if (!TestNotNull(TEXT("Quest factory loaded"), FactoryClass) || !TestNotNull(TEXT("Quest Blueprint type"), BlueprintClass)) { return false; }
	TStrongObjectPtr<UFactory> Factory(NewObject<UFactory>(GetTransientPackage(), FactoryClass));
	TStrongObjectPtr<UBlueprint> Blueprint(CastChecked<UBlueprint>(Factory->FactoryCreateNew(BlueprintClass, GetTransientPackage(),
		MakeUniqueObjectName(GetTransientPackage(), BlueprintClass, TEXT("PrerequisiteDetails")), RF_Transient, nullptr, GWarn, TEXT("DetailsTest"))));
	TStrongObjectPtr<UBlueprint> ConditionBlueprint(RPGConditionAuthoring::MakePredicate(URPGCondition::StaticClass()));
	auto* Definition = Blueprint->GeneratedClass->GetDefaultObject();
	auto* Field = FindFProperty<FStructProperty>(Definition->GetClass(), TEXT("Prerequisites"));
	if (!TestNotNull(TEXT("Quest prerequisites field"), Field)) { return false; }
	auto& Query = *Field->ContainerPtrToValuePtr<FRPGConditionQuery>(Definition);
	FWorldConditionRPGPredicate Predicate;
	Predicate.Condition = NewObject<URPGCondition>(Definition, ConditionBlueprint->GeneratedClass);
	Query.Conditions.AddCondition(FWorldConditionEditable(0, EWorldConditionOperator::Copy, FConstStructView::Make(Predicate)));
	Query.Conditions.AddCondition(FWorldConditionEditable(0, EWorldConditionOperator::And, FConstStructView::Make(Predicate)));
	auto& Module = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
	FDetailsViewArgs Args; Args.bAllowSearch = false;
	auto View = Module.CreateDetailView(Args);
	View->SetObject(Definition);
	View->Tick(FGeometry(), FPlatformTime::Seconds(), 0.01f);
	TestTrue(TEXT("Official customization module is loaded"), FModuleManager::Get().IsModuleLoaded(TEXT("WorldConditionsEditor")));
	auto Generator = Module.CreatePropertyRowGenerator(FPropertyRowGeneratorArgs());
	Generator->SetObjects({ Definition });
	const auto& Tree = Generator->GetRootTreeNodes();
	TestEqual(TEXT("Only one visible Conditions editor"), RPGConditionAuthoring::CountProperties(Tree, TEXT("Conditions")), 1);
	TestEqual(TEXT("The inlined prerequisite wrapper is hidden"), RPGConditionAuthoring::CountProperties(Tree, TEXT("Prerequisites")), 0);
	TestEqual(TEXT("Internal object storage is hidden"), RPGConditionAuthoring::CountProperties(Tree, TEXT("InstancedConditions")), 0);
	bool bHasConditionsCategory = false;
	for (const auto& Node : Tree)
	{ bHasConditionsCategory |= Node->GetNodeType() == EDetailNodeType::Category && Node->GetNodeName() == TEXT("Conditions"); }
	TestTrue(TEXT("Keep the standalone Conditions category"), bHasConditionsCategory);

	auto Header = RPGConditionAuthoring::Find(Generator->GetRootTreeNodes(), TEXT("Conditions"));
	auto Rows = Header ? Header->GetChildHandle(TEXT("EditableConditions")) : nullptr;
	if (!TestTrue(TEXT("Official editable rows exposed in the real Details panel"), Rows.IsValid() && Rows->IsValidHandle())) { return false; }
	auto Array = Rows->AsArray();
	if (!TestTrue(TEXT("Official array editor available"), Array.IsValid())) { return false; }
	auto Depth = Array->GetElement(1)->GetChildHandle(TEXT("ExpressionDepth"));
	{
		FScopedTransaction Transaction(FText::FromString(TEXT("Test prerequisite parentheses")));
		Definition->SetFlags(RF_Transactional); Definition->Modify();
		TestEqual(TEXT("Set grouping with the official property"), Depth->SetValue(uint8(1)), FPropertyAccess::Success);
	}
	FString Diagnostic;
	TestTrue(TEXT("Edited official expression is valid"), Query.Validate(Diagnostic));
	uint8 ConfiguredDepth = 0; Depth->GetValue(ConfiguredDepth);
	TestEqual(TEXT("Official grouping property changed"), ConfiguredDepth, uint8(1));
	TestTrue(TEXT("One Undo restores expression edit"), GEditor->UndoTransaction());
	uint8 Value = 255; Depth->GetValue(Value);
	TestEqual(TEXT("Grouping restored"), Value, uint8(0));
	View->SetObject(nullptr);
	Blueprint->ClearFlags(RF_Standalone); ConditionBlueprint->ClearFlags(RF_Standalone);
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FInteractionConditionDetailsTest, "IronicRPG.RPGEditor.Conditions.InteractionDetails",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FInteractionConditionDetailsTest::RunTest(const FString&)
{
	UClass* ComponentClass = FindObject<UClass>(nullptr, TEXT("/Script/InteractionSystem.InteractableComponent"));
	UClass* ItemConditionClass = FindObject<UClass>(nullptr, TEXT("/Script/ItemSystem.HasMatchingItemInstanceCondition"));
	if (!TestNotNull(TEXT("Existing interactable class"), ComponentClass) ||
		!TestNotNull(TEXT("Shared item condition is available to the editor"), ItemConditionClass)) { return false; }

	TStrongObjectPtr<UObject> Component(NewObject<UObject>(GetTransientPackage(), ComponentClass));
	const auto* Definition = FindFProperty<FStructProperty>(ComponentClass, TEXT("Interaction"));
	const auto* Field = Definition ? FindFProperty<FStructProperty>(Definition->Struct, TEXT("Conditions")) : nullptr;
	if (!TestNotNull(TEXT("Conditions are authored on the existing interaction definition"), Field)) { return false; }
	void* DefinitionData = Definition->ContainerPtrToValuePtr<void>(Component.Get());
	auto& Query = *Field->ContainerPtrToValuePtr<FRPGConditionQuery>(DefinitionData);
	FWorldConditionRPGPredicate Predicate;
	Predicate.Condition = NewObject<URPGCondition>(Component.Get(), ItemConditionClass);
	Query.Conditions.AddCondition(FWorldConditionEditable(0, EWorldConditionOperator::Copy, FConstStructView::Make(Predicate)));

	auto& Module = FModuleManager::LoadModuleChecked<FPropertyEditorModule>(TEXT("PropertyEditor"));
	auto Generator = Module.CreatePropertyRowGenerator(FPropertyRowGeneratorArgs());
	Generator->SetObjects({ Component.Get() });
	const auto Interaction = RPGConditionAuthoring::Find(Generator->GetRootTreeNodes(), TEXT("Interaction"));
	if (!TestTrue(TEXT("Interaction definition is visible in Details"), Interaction.IsValid())) { return false; }
	auto Wrapper = Interaction->GetChildHandle(TEXT("Conditions"));
	auto Expression = Wrapper && Wrapper->IsValidHandle() ? Wrapper->GetChildHandle(TEXT("Conditions")) : nullptr;
	if (!TestTrue(TEXT("The official expression editor is available"), Expression && Expression->IsValidHandle())) { return false; }
	auto Rows = Expression->GetChildHandle(TEXT("EditableConditions"));
	TestTrue(TEXT("Details exposes the item condition row"), Rows && Rows->IsValidHandle() && Rows->AsArray().IsValid());
	TestEqual(TEXT("Internal condition storage stays hidden"),
		RPGConditionAuthoring::CountProperties(Generator->GetRootTreeNodes(), TEXT("InstancedConditions")), 0);
	return true;
}
#endif
