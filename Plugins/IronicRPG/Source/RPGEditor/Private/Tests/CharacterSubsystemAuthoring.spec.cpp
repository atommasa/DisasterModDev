// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "AssetRegistry/AssetData.h"
#include "BlueprintEditor.h"
#include "BlueprintEditorModule.h"
#include "Characters/CharacterAsset.h"
#include "EdGraph/EdGraph.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Framework/Docking/TabManager.h"
#include "Items/ItemAsset.h"
#include "IDetailsView.h"
#include "K2Node_CallFunction.h"
#include "K2Node_FunctionEntry.h"
#include "K2Node_MakeStruct.h"
#include "K2Node_VariableSet.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Kismet2/StructureEditorUtils.h"
#include "Misc/AutomationTest.h"
#include "RPGIdGraphPin.h"
#include "RPGIdBlueprintAssetType.h"
#include "SKismetInspector.h"
#include "SMyBlueprint.h"
#include "SRPGIdAssetPicker.h"
#include "Subsystems/AssetEditorSubsystem.h"
#include "StructUtils/UserDefinedStruct.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"
#include "UserDefinedStructure/UserDefinedStructEditorData.h"
#include "Widgets/Docking/SDockTab.h"

namespace
{
	TSharedPtr<SRPGIdAssetPicker> FindIdPicker(const TSharedRef<SWidget>& Widget)
	{
		if (Widget->GetType() == TEXT("SRPGIdAssetPicker")) { return StaticCastSharedRef<SRPGIdAssetPicker>(Widget); }
		FChildren* Children = Widget->GetChildren();
		for (int32 Index = 0; Children && Index < Children->Num(); ++Index)
		{
			if (auto Picker = FindIdPicker(Children->GetChildAt(Index))) { return Picker; }
		}
		return nullptr;
	}

	bool HasAssetTypeSelector(const TSharedRef<SWidget>& Widget)
	{
		if (Widget->GetTag() == TEXT("RPGIdAssetTypeSelector")) { return true; }
		FChildren* Children = Widget->GetChildren();
		for (int32 Index = 0; Children && Index < Children->Num(); ++Index)
		{
			if (HasAssetTypeSelector(Children->GetChildAt(Index))) { return true; }
		}
		return false;
	}

	FAssetData MakePickerAsset(const UClass& AssetClass, FName Type, FName Id)
	{
		FAssetDataTagMap Tags;
		Tags.Add(FPrimaryAssetId::PrimaryAssetTypeTag, Type.ToString());
		Tags.Add(FPrimaryAssetId::PrimaryAssetNameTag, Id.ToString());
		const FName PackageName(*(TEXT("/Temp/CharacterIdPicker/") + Id.ToString()));
		return FAssetData(PackageName, TEXT("/Temp/CharacterIdPicker"), Id, AssetClass.GetClassPathName(), MoveTemp(Tags));
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCharacterSubsystemIdPinTest, "IronicRPG.RPGId.CharacterSubsystem.CharacterOnlyValuePins",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCharacterSubsystemIdPinTest::RunTest(const FString&)
{
	const UClass* CharacterSubsystem = FindObject<UClass>(nullptr, TEXT("/Script/CharacterSystem.CharacterSubsystem"));
	if (!TestNotNull(TEXT("Character subsystem class is loaded"), CharacterSubsystem)) { return false; }

	const FName BlueprintName = MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), TEXT("CharacterIdPickerTest"));
	const TStrongObjectPtr<UBlueprint> Blueprint(FKismetEditorUtilities::CreateBlueprint(UObject::StaticClass(), GetTransientPackage(),
		BlueprintName, BPTYPE_Normal, UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass(), TEXT("CharacterIdPickerTest")));
	if (!TestNotNull(TEXT("The graph has a generated Blueprint class"), Blueprint.IsValid() ? Blueprint->GeneratedClass.Get() : nullptr)) { return false; }
	UEdGraph* Graph = NewObject<UEdGraph>(Blueprint.Get());
	Graph->Schema = UEdGraphSchema_K2::StaticClass();
	const FAssetData Character = MakePickerAsset(*UCharacterAsset::StaticClass(), TEXT("Character"), TEXT("c9780"));
	const FAssetData Item = MakePickerAsset(*UItemAsset::StaticClass(), TEXT("Item"), TEXT("i9780"));
	const FRPGIdGraphPinFactory PinFactory;

	const FName Functions[] = { TEXT("FindCharactersById"), TEXT("SpawnCharacterAsync"), TEXT("GetCharacterRosterState"),
		TEXT("GetCharacterRosterPresentation"), TEXT("UnlockCharacter"), TEXT("EndCharacterTemporaryLeave"), TEXT("SetPartyMemberRequired"),
		TEXT("IsPartyMemberRequired"), TEXT("CanEditPartyMembership"), TEXT("BeginCharacterTemporaryLeave"), TEXT("GetPartyMemberInstanceById"),
		TEXT("AddPartyMember"), TEXT("RemovePartyMember"), TEXT("IsPartyMember"), TEXT("GetPartyIndexById"), TEXT("CanJoinParty"),
		TEXT("SwitchPlayerCharacterById") };

	for (const FName Name : Functions)
	{
		const FString Context = Name.ToString();
		const UFunction* Function = CharacterSubsystem->FindFunctionByName(Name);
		if (!TestNotNull(Context + TEXT(" is reflected"), Function)) { continue; }
		const FProperty* IdParameter = Function->FindPropertyByName(TEXT("Id"));
		if (!TestNotNull(Context + TEXT(" has an ID parameter"), IdParameter)) { continue; }
		TestEqual(Context + TEXT(" has Character metadata"), IdParameter->GetMetaData(ID_TYPE_TAG), FString(TEXT("Character")));
		TestFalse(Context + TEXT(" accepts ID by value"), IdParameter->HasAnyPropertyFlags(CPF_ReferenceParm));
		FGraphNodeCreator<UK2Node_CallFunction> Creator(*Graph);
		UK2Node_CallFunction* Call = Creator.CreateNode();
		Call->SetFromFunction(Function);
		Creator.Finalize();
		UEdGraphPin* IdPin = Call->FindPin(TEXT("Id"), EGPD_Input);
		if (!TestNotNull(Context + TEXT(" has an ID input pin"), IdPin)) { continue; }
		TestFalse(Context + TEXT(" allows literal IDs"), IdPin->bDefaultValueIsIgnored);
		const TSharedPtr<SGraphPin> PinWidget = PinFactory.CreatePin(IdPin);
		if (!TestTrue(Context + TEXT(" has an RPG ID widget"), PinWidget.IsValid())) { continue; }
		const auto Picker = FindIdPicker(PinWidget.ToSharedRef());
		if (!TestTrue(Context + TEXT(" has an asset picker"), Picker.IsValid())) { continue; }
		TestEqual(Context + TEXT(" scopes the picker to Character"), Picker->LimitedType.Get(NAME_None), FName(TEXT("Character")));
		TestFalse(Context + TEXT(" offers a Character asset"), Picker->ShouldFilterAsset(Character));
		TestTrue(Context + TEXT(" excludes an Item asset"), Picker->ShouldFilterAsset(Item));
		const FString Before = IdPin->GetDefaultAsString();
		Picker->SelectAsset(Item);
		TestEqual(Context + TEXT(" refuses a non-Character selection"), IdPin->GetDefaultAsString(), Before);
	}
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGIdBlueprintAssetTypeTest, "IronicRPG.RPGId.Blueprint.AssetTypePicker",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FRPGIdBlueprintAssetTypeTest::RunTest(const FString&)
{
	const FName BlueprintName = MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), TEXT("RPGIdAssetTypeTest"));
	const TStrongObjectPtr<UBlueprint> Blueprint(FKismetEditorUtilities::CreateBlueprint(UObject::StaticClass(), GetTransientPackage(),
		BlueprintName, BPTYPE_Normal, UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass(), TEXT("RPGIdAssetTypeTest")));
	if (!TestTrue(TEXT("Blueprint is created"), Blueprint.IsValid())) { return false; }

	const FName CharacterType(TEXT("Character"));
	const FName ItemType(TEXT("Item"));
	const FAssetData Character = MakePickerAsset(*UCharacterAsset::StaticClass(), CharacterType, TEXT("c9780"));
	const FAssetData Item = MakePickerAsset(*UItemAsset::StaticClass(), ItemType, TEXT("i9780"));
	FEdGraphPinType IdType;
	IdType.PinCategory = UEdGraphSchema_K2::PC_Struct;
	IdType.PinSubCategoryObject = FRPGId::StaticStruct();
	const FName MemberName(TEXT("CharacterId"));
	if (!TestTrue(TEXT("RPG ID member is added"), FBlueprintEditorUtils::AddMemberVariable(Blueprint.Get(), MemberName, IdType))) { return false; }
	RPGIdBlueprintAssetType::SetMemberType(*Blueprint, MemberName, CharacterType);

	const FName FunctionName(TEXT("UseRPGIds"));
	const FName FirstName(TEXT("FirstId"));
	const FName SecondName(TEXT("SecondId"));
	const FName ReferenceName(TEXT("ReferenceId"));
	UEdGraph* Definition = FBlueprintEditorUtils::CreateNewGraph(Blueprint.Get(), FunctionName, UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
	FBlueprintEditorUtils::AddFunctionGraph<UFunction>(Blueprint.Get(), Definition, true, nullptr);
	TArray<UK2Node_FunctionEntry*> Entries;
	Definition->GetNodesOfClass(Entries);
	if (!TestEqual(TEXT("Function has an entry"), Entries.Num(), 1)) { return false; }
	UK2Node_FunctionEntry& Entry = *Entries[0];
	Entry.CreateUserDefinedPin(FirstName, IdType, EGPD_Output);
	Entry.CreateUserDefinedPin(SecondName, IdType, EGPD_Output);
	FEdGraphPinType ReferenceType = IdType;
	ReferenceType.bIsReference = true;
	Entry.CreateUserDefinedPin(ReferenceName, ReferenceType, EGPD_Output);
	RPGIdBlueprintAssetType::SetInputType(Entry, FirstName, CharacterType);
	RPGIdBlueprintAssetType::SetInputType(Entry, SecondName, ItemType);
	FKismetEditorUtilities::CompileBlueprint(Blueprint.Get());
	const UFunction* Function = Blueprint->GeneratedClass->FindFunctionByName(FunctionName);
	if (!TestNotNull(TEXT("RPG ID function compiles"), Function)) { return false; }

	const FProperty* Member = Blueprint->GeneratedClass->FindPropertyByName(MemberName);
	if (!TestNotNull(TEXT("RPG ID member compiles"), Member)) { return false; }
	TestEqual(TEXT("Compiled member keeps IdType metadata"), Member->GetMetaData(ID_TYPE_TAG), CharacterType.ToString());
	TestEqual(TEXT("Compiled function keeps first input metadata"), Function->GetMetaData(TEXT("RPGIdAssetType.FirstId")), CharacterType.ToString());
	TestEqual(TEXT("Compiled function keeps second input metadata"), Function->GetMetaData(TEXT("RPGIdAssetType.SecondId")), ItemType.ToString());

	UEdGraph* UseGraph = NewObject<UEdGraph>(Blueprint.Get());
	UseGraph->Schema = UEdGraphSchema_K2::StaticClass();
	FGraphNodeCreator<UK2Node_VariableSet> SetCreator(*UseGraph);
	UK2Node_VariableSet* Set = SetCreator.CreateNode();
	Set->VariableReference.SetSelfMember(MemberName, FBlueprintEditorUtils::FindMemberVariableGuidByName(Blueprint.Get(), MemberName));
	SetCreator.Finalize();
	FGraphNodeCreator<UK2Node_CallFunction> CallCreator(*UseGraph);
	UK2Node_CallFunction* Call = CallCreator.CreateNode();
	Call->SetFromFunction(Function);
	CallCreator.Finalize();

	const FRPGIdGraphPinFactory Factory;
	const TSharedPtr<SGraphPin> MemberWidget = Factory.CreatePin(Set->FindPin(MemberName, EGPD_Input));
	const TSharedPtr<SGraphPin> FirstWidget = Factory.CreatePin(Call->FindPin(FirstName, EGPD_Input));
	const TSharedPtr<SGraphPin> SecondWidget = Factory.CreatePin(Call->FindPin(SecondName, EGPD_Input));
	if (!TestTrue(TEXT("All pins have RPG ID widgets"), MemberWidget && FirstWidget && SecondWidget)) { return false; }
	const TSharedPtr<SRPGIdAssetPicker> MemberPicker = FindIdPicker(MemberWidget.ToSharedRef());
	const TSharedPtr<SRPGIdAssetPicker> FirstPicker = FindIdPicker(FirstWidget.ToSharedRef());
	const TSharedPtr<SRPGIdAssetPicker> SecondPicker = FindIdPicker(SecondWidget.ToSharedRef());
	if (!TestTrue(TEXT("All pins have RPG ID pickers"), MemberPicker && FirstPicker && SecondPicker)) { return false; }
	TestFalse(TEXT("Set variable offers Character"), MemberPicker->ShouldFilterAsset(Character));
	TestTrue(TEXT("Set variable filters Item"), MemberPicker->ShouldFilterAsset(Item));
	TestFalse(TEXT("First input offers Character"), FirstPicker->ShouldFilterAsset(Character));
	TestTrue(TEXT("First input filters Item"), FirstPicker->ShouldFilterAsset(Item));
	TestTrue(TEXT("Second input filters Character"), SecondPicker->ShouldFilterAsset(Character));
	TestFalse(TEXT("Second input offers Item"), SecondPicker->ShouldFilterAsset(Item));

	UEdGraphPin* FirstCallPin = Call->FindPinChecked(FirstName, EGPD_Input);
	FirstPicker->SelectAsset(Character);
	const FString ExistingValue = FirstCallPin->GetDefaultAsString();
	TestTrue(TEXT("Selecting Character writes its RPG ID"), ExistingValue.Contains(TEXT("c9780")));
	RPGIdBlueprintAssetType::SetInputType(Entry, FirstName, ItemType);
	TestFalse(TEXT("An existing call picker immediately offers the new AssetType"), FirstPicker->ShouldFilterAsset(Item));
	TestTrue(TEXT("An existing call picker immediately filters the previous AssetType"), FirstPicker->ShouldFilterAsset(Character));
	TestEqual(TEXT("Changing the restriction preserves the existing value"), FirstCallPin->GetDefaultAsString(), ExistingValue);
	RPGIdBlueprintAssetType::SetInputType(Entry, FirstName, NAME_None);
	TestFalse(TEXT("Any Type accepts the previous type"), FirstPicker->ShouldFilterAsset(Character));
	TestFalse(TEXT("Any Type accepts the new type"), FirstPicker->ShouldFilterAsset(Item));
	TestTrue(TEXT("Clearing first input leaves second input restricted"), SecondPicker->ShouldFilterAsset(Character));

	for (const FName Input : { FirstName, SecondName })
	{
		const TSharedPtr<SGraphPin> DetailsPin = Factory.CreatePin(Entry.FindPin(Input, EGPD_Output));
		if (!TestTrue(TEXT("Function entry input has an RPG ID pin widget"), DetailsPin.IsValid())) { return false; }
		TestFalse(TEXT("The graph pin has no Asset Type dropdown"), HasAssetTypeSelector(DetailsPin.ToSharedRef()));
		DetailsPin->SetOnlyShowDefaultValue(true);
		const TSharedRef<SWidget> DefaultValueWidget = DetailsPin->GetDefaultValueWidget();
		TestTrue(TEXT("The parameter's expanded default-value controls include its selector"), HasAssetTypeSelector(DefaultValueWidget));
		TestTrue(TEXT("The parameter still has a default-value picker"), FindIdPicker(DefaultValueWidget).IsValid());
	}

	FBlueprintEditorModule& Kismet = FModuleManager::GetModuleChecked<FBlueprintEditorModule>("Kismet");
	const TSharedRef<FBlueprintEditor> Editor = StaticCastSharedRef<FBlueprintEditor>(
		Kismet.CreateBlueprintEditor(EToolkitMode::Standalone, nullptr, Blueprint.Get()));
	const TSharedRef<SKismetInspector> Inspector = Editor->GetInspector();
	const TSharedPtr<IDetailsView> Details = Inspector->GetPropertyView();
	if (TestTrue(TEXT("Blueprint editor has a Details panel and My Blueprint list"), Details && Editor->GetMyBlueprintWidget()))
	{
		TSet<FName> Rows;
		const FIsCustomRowVisible PreviousVisibility = Details->GetIsCustomRowVisibleDelegate();
		Details->SetIsCustomRowVisibleDelegate(FIsCustomRowVisible::CreateLambda([&Rows, PreviousVisibility](FName Row, FName Category)
		{
			if (Category == TEXT("Variable") || Category == TEXT("Inputs") || Category == TEXT("RPGIdInputAssetTypes"))
			{
				Rows.Add(Category == TEXT("RPGIdInputAssetTypes") ? Category : Row);
			}
			return !PreviousVisibility.IsBound() || PreviousVisibility.Execute(Row, Category);
		}));

		Editor->GetMyBlueprintWidget()->SelectItemByName(MemberName, ESelectInfo::OnMouseClick);
		Inspector->Tick(FGeometry(), FPlatformTime::Seconds(), 0.0f);
		Details->ForceRefresh();
		TestTrue(TEXT("My Blueprint member selection exposes Asset Type"), Rows.Contains(TEXT("RPGIdAssetType")));
		Rows.Reset();
		Editor->GetMyBlueprintWidget()->SelectItemByName(FunctionName, ESelectInfo::OnMouseClick);
		Inspector->Tick(FGeometry(), FPlatformTime::Seconds(), 0.0f);
		Details->ForceRefresh();
		TestFalse(TEXT("Function details omit the separate RPG ID category"), Rows.Contains(TEXT("RPGIdInputAssetTypes")));
		TestFalse(TEXT("A by-value input keeps its selector inside its expanded controls"), Rows.Contains(FirstName));
		TestTrue(TEXT("A reference input exposes its selector in Inputs"), Rows.Contains(ReferenceName));

		const FName Renamed(TEXT("RenamedId"));
		Entry.RenameUserDefinedPin(SecondName, Renamed);
		// The Blueprint Details rename command updates the definition after renaming the live pin.
		for (const TSharedPtr<FUserPinInfo>& Input : Entry.UserDefinedPins)
		{
			if (Input->PinName == SecondName)
			{
				Input->PinName = Renamed;
				break;
			}
		}
		TestEqual(TEXT("Renaming an input carries its restriction to the new name"), RPGIdBlueprintAssetType::GetInputType(Entry, Renamed), ItemType);
		TestTrue(TEXT("Renaming clears the old name"), RPGIdBlueprintAssetType::GetInputType(Entry, SecondName).IsNone());
		GetDefault<UEdGraphSchema_K2>()->HandleParameterDefaultValueChanged(&Entry);
		Inspector->Tick(FGeometry(), FPlatformTime::Seconds(), 0.0f);
		Details->ForceRefresh();
		Entry.RemoveUserDefinedPinByName(Renamed);
		GetDefault<UEdGraphSchema_K2>()->HandleParameterDefaultValueChanged(&Entry);
		TestTrue(TEXT("Deleting an input clears its restriction"), RPGIdBlueprintAssetType::GetInputType(Entry, Renamed).IsNone());
		Entry.CreateUserDefinedPin(Renamed, IdType, EGPD_Output);
		TestTrue(TEXT("A new same-name input is unrestricted"), RPGIdBlueprintAssetType::GetInputType(Entry, Renamed).IsNone());
		Details->SetIsCustomRowVisibleDelegate(PreviousVisibility);
	}
	Editor->CloseWindow(EAssetEditorCloseReason::AssetEditorHostClosed);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FStructRPGIdAssetTypeTest, "IronicRPG.RPGId.Blueprint.StructMemberAssetType",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FStructRPGIdAssetTypeTest::RunTest(const FString&)
{
	const FName StructName = MakeUniqueObjectName(GetTransientPackage(), UUserDefinedStruct::StaticClass(), TEXT("RPGIdStructAssetType"));
	const TStrongObjectPtr<UUserDefinedStruct> Struct(FStructureEditorUtils::CreateUserDefinedStruct(GetTransientPackage(), StructName, RF_Transient));
	if (!TestTrue(TEXT("User-defined struct is created"), Struct.IsValid())) { return false; }
	const FGuid MemberGuid = FStructureEditorUtils::GetVarDesc(Struct.Get())[0].VarGuid;
	FEdGraphPinType IdType;
	IdType.PinCategory = UEdGraphSchema_K2::PC_Struct;
	IdType.PinSubCategoryObject = FRPGId::StaticStruct();
	if (!TestTrue(TEXT("User-defined struct member can use RPG ID"), FStructureEditorUtils::ChangeVariableType(Struct.Get(), MemberGuid, IdType)))
	{
		return false;
	}

	FBlueprintEditorModule& Kismet = FModuleManager::GetModuleChecked<FBlueprintEditorModule>("Kismet");
	const TSharedRef<IUserDefinedStructureEditor> Editor = Kismet.CreateUserDefinedStructEditor(EToolkitMode::Standalone, nullptr, Struct.Get());
	const TSharedPtr<SDockTab> DefaultTab = Editor->GetTabManager()->TryInvokeTab(FTabId(TEXT("UserDefinedStruct_DefaultValuesEditor")));
	if (TestTrue(TEXT("The native Struct Default Values tab has a Details view"), DefaultTab && DefaultTab->GetContent()->GetType() == TEXT("SDetailsView")))
	{
		const TSharedRef<IDetailsView> Details = StaticCastSharedRef<IDetailsView>(DefaultTab->GetContent());
		bool bFoundMemberSelector = false;
		const FIsCustomRowVisible PreviousVisibility = Details->GetIsCustomRowVisibleDelegate();
		Details->SetIsCustomRowVisibleDelegate(FIsCustomRowVisible::CreateLambda([&bFoundMemberSelector, PreviousVisibility](FName Row, FName Category)
		{
			bFoundMemberSelector |= Row == TEXT("RPGIdStructMemberAssetType");
			return !PreviousVisibility.IsBound() || PreviousVisibility.Execute(Row, Category);
		}));
		Details->ForceRefresh();
		TestTrue(TEXT("Struct Default Values contains an Asset Type row for the FRPGId member"), bFoundMemberSelector);
		Details->SetIsCustomRowVisibleDelegate(PreviousVisibility);
	}
	const FName ItemType(TEXT("Item"));
	TestTrue(TEXT("Struct member stores its type"), RPGIdBlueprintAssetType::SetStructMemberType(*Struct, MemberGuid, ItemType));
	TestTrue(TEXT("Renaming a member succeeds"), FStructureEditorUtils::RenameVariable(Struct.Get(), MemberGuid, TEXT("Selected Item")));
	Editor->CloseWindow(EAssetEditorCloseReason::AssetEditorHostClosed);
	const FProperty* Property = FStructureEditorUtils::GetPropertyByGuid(Struct.Get(), MemberGuid);
	if (!TestNotNull(TEXT("The renamed struct member compiles"), Property)) { return false; }
	TestEqual(TEXT("Compiled member keeps IdType metadata after renaming"), Property->GetMetaData(ID_TYPE_TAG), ItemType.ToString());

	TestTrue(TEXT("Any Type removes the struct member restriction"), RPGIdBlueprintAssetType::SetStructMemberType(*Struct, MemberGuid, NAME_None));
	Property = FStructureEditorUtils::GetPropertyByGuid(Struct.Get(), MemberGuid);
	TestTrue(TEXT("Compiled member is unrestricted"), Property && !Property->HasMetaData(ID_TYPE_TAG));
	TestTrue(TEXT("The member can be restricted again"), RPGIdBlueprintAssetType::SetStructMemberType(*Struct, MemberGuid, ItemType));

	const FName OuterName = MakeUniqueObjectName(GetTransientPackage(), UUserDefinedStruct::StaticClass(), TEXT("RPGIdOuterStruct"));
	const TStrongObjectPtr<UUserDefinedStruct> Outer(FStructureEditorUtils::CreateUserDefinedStruct(GetTransientPackage(), OuterName, RF_Transient));
	if (!TestTrue(TEXT("A containing struct is created"), Outer.IsValid())) { return false; }
	const FGuid OuterMemberGuid = FStructureEditorUtils::GetVarDesc(Outer.Get())[0].VarGuid;
	FEdGraphPinType StructType = IdType;
	StructType.PinSubCategoryObject = Struct.Get();
	if (!TestTrue(TEXT("The containing struct can own the user-defined struct"),
		FStructureEditorUtils::ChangeVariableType(Outer.Get(), OuterMemberGuid, StructType))) { return false; }
	const FProperty* OuterProperty = FStructureEditorUtils::GetPropertyByGuid(Outer.Get(), OuterMemberGuid);
	Property = FStructureEditorUtils::GetPropertyByGuid(Struct.Get(), MemberGuid);
	if (!TestTrue(TEXT("Both struct members compile"), Property && OuterProperty)) { return false; }

	const FName BlueprintName = MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), TEXT("RPGIdStructAssetTypeTest"));
	const TStrongObjectPtr<UBlueprint> Blueprint(FKismetEditorUtilities::CreateBlueprint(UObject::StaticClass(), GetTransientPackage(),
		BlueprintName, BPTYPE_Normal, UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass(), TEXT("RPGIdStructAssetTypeTest")));
	if (!TestTrue(TEXT("Blueprint fixture is created"), Blueprint.IsValid())) { return false; }
	const TStrongObjectPtr<UEdGraph> Graph(NewObject<UEdGraph>(Blueprint.Get()));
	Graph->Schema = UEdGraphSchema_K2::StaticClass();
	FGraphNodeCreator<UK2Node_MakeStruct> Creator(*Graph);
	UK2Node_MakeStruct* Make = Creator.CreateNode();
	Make->StructType = Struct.Get();
	Creator.Finalize();
	const FRPGIdGraphPinFactory Factory;
	const TSharedPtr<SGraphPin> PinWidget = Factory.CreatePin(Make->FindPin(Property->GetFName(), EGPD_Input));
	if (!TestTrue(TEXT("Make Struct member supports the RPG ID pin widget"), PinWidget.IsValid())) { return false; }
	const TSharedPtr<SRPGIdAssetPicker> Picker = FindIdPicker(PinWidget.ToSharedRef());
	if (!TestTrue(TEXT("Make Struct member has an asset picker"), Picker.IsValid())) { return false; }
	TestFalse(TEXT("The member picker offers Item"), Picker->ShouldFilterAsset(MakePickerAsset(*UItemAsset::StaticClass(), ItemType, TEXT("i9780"))));
	TestTrue(TEXT("The member picker filters Character"),
		Picker->ShouldFilterAsset(MakePickerAsset(*UCharacterAsset::StaticClass(), TEXT("Character"), TEXT("c9780"))));

	FGraphNodeCreator<UK2Node_MakeStruct> OuterCreator(*Graph);
	UK2Node_MakeStruct* MakeOuter = OuterCreator.CreateNode();
	MakeOuter->StructType = Outer.Get();
	OuterCreator.Finalize();
	UEdGraphPin* StructPin = MakeOuter->FindPin(OuterProperty->GetFName(), EGPD_Input);
	if (!TestNotNull(TEXT("Make Struct has a nested struct input"), StructPin)) { return false; }
	Graph->GetSchema()->SplitPin(StructPin);
	const TSharedPtr<SGraphPin> SplitWidget = Factory.CreatePin(StructPin->SubPins.IsEmpty() ? nullptr : StructPin->SubPins[0]);
	if (!TestTrue(TEXT("Split member supports the RPG ID pin widget"), SplitWidget.IsValid())) { return false; }
	const TSharedPtr<SRPGIdAssetPicker> SplitPicker = FindIdPicker(SplitWidget.ToSharedRef());
	if (!TestTrue(TEXT("Split member has an asset picker"), SplitPicker.IsValid())) { return false; }
	TestEqual(TEXT("Split member resolves IdType even with underscores in the parent name"), SplitPicker->LimitedType.Get(NAME_None), ItemType);

	return true;
}

#endif
