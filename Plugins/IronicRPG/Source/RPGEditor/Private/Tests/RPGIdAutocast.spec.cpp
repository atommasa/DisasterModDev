// Copyright Ironic Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR

#include "Assets/RPGAssetLibrary.h"
#include "EdGraph/EdGraph.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "K2Node_CallFunction.h"
#include "K2Node_FunctionEntry.h"
#include "K2Node_FunctionResult.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/AutomationTest.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/StructOnScope.h"
#include "UObject/UnrealType.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGIdAutocastTest, "IronicRPG.RPGId.Blueprint.AutocastToNameAndString",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRPGIdAutocastTest::RunTest(const FString&)
{
	const FName FixtureName(TEXT("RPGIdAutocastTest"));
	const FName FunctionName(TEXT("ConvertId"));
	const FName IdName(TEXT("RPGId"));
	const FName NameResult(TEXT("AsName"));
	const FName StringResult(TEXT("AsString"));
	const FName BlueprintName = MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), FixtureName);
	const TStrongObjectPtr<UBlueprint> Blueprint(FKismetEditorUtilities::CreateBlueprint(UObject::StaticClass(), GetTransientPackage(),
		BlueprintName, BPTYPE_Normal, UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass(), FixtureName));
	if (!TestTrue(TEXT("A test Blueprint is created"), Blueprint.IsValid())) { return false; }

	UEdGraph* Graph = FBlueprintEditorUtils::CreateNewGraph(Blueprint.Get(), FunctionName, UEdGraph::StaticClass(), UEdGraphSchema_K2::StaticClass());
	FBlueprintEditorUtils::AddFunctionGraph<UFunction>(Blueprint.Get(), Graph, true, nullptr);
	TArray<UK2Node_FunctionEntry*> Entries;
	Graph->GetNodesOfClass(Entries);
	if (!TestEqual(TEXT("The function has an entry node"), Entries.Num(), 1)) { return false; }
	UK2Node_FunctionEntry* Entry = Entries[0];
	UK2Node_FunctionResult* Result = FBlueprintEditorUtils::FindOrCreateFunctionResultNode(Entry);
	if (!TestNotNull(TEXT("The function has a result node"), Result)) { return false; }

	FEdGraphPinType IdType;
	IdType.PinCategory = UEdGraphSchema_K2::PC_Struct;
	IdType.PinSubCategoryObject = FRPGId::StaticStruct();
	FEdGraphPinType NameType;
	NameType.PinCategory = UEdGraphSchema_K2::PC_Name;
	FEdGraphPinType StringType;
	StringType.PinCategory = UEdGraphSchema_K2::PC_String;
	UEdGraphPin* IdPin = Entry->CreateUserDefinedPin(IdName, IdType, EGPD_Output);
	UEdGraphPin* NamePin = Result->CreateUserDefinedPin(NameResult, NameType, EGPD_Input);
	UEdGraphPin* StringPin = Result->CreateUserDefinedPin(StringResult, StringType, EGPD_Input);

	const UEdGraphSchema* Schema = Graph->GetSchema();
	auto ConnectAndVerifyAutocast = [this, Schema, IdPin](UEdGraphPin* Target, FName ExpectedFunction)
	{
		if (!TestTrue(TEXT("K2 accepts the connection and inserts a conversion"), Schema->TryCreateConnection(IdPin, Target))) { return false; }
		if (!TestEqual(TEXT("The target is connected to one node"), Target->LinkedTo.Num(), 1)) { return false; }
		const UK2Node_CallFunction* Conversion = Cast<UK2Node_CallFunction>(Target->LinkedTo[0]->GetOwningNode());
		const UFunction* Function = Conversion ? Conversion->GetTargetFunction() : nullptr;
		return TestTrue(TEXT("The inserted node uses the expected RPG ID conversion"),
			Function && Function->GetOwnerClass() == URPGAssetLibrary::StaticClass() && Function->GetFName() == ExpectedFunction);
	};

	if (!ConnectAndVerifyAutocast(NamePin, GET_FUNCTION_NAME_CHECKED(URPGAssetLibrary, Conv_RPGIdToName)) ||
		!ConnectAndVerifyAutocast(StringPin, GET_FUNCTION_NAME_CHECKED(URPGAssetLibrary, Conv_RPGIdToString)))
	{
		return false;
	}
	FKismetEditorUtilities::CompileBlueprint(Blueprint.Get());
	if (!TestTrue(TEXT("The Blueprint with both conversions compiles"), Blueprint->Status != BS_Error)) { return false; }
	UFunction* Function = Blueprint->GeneratedClass->FindFunctionByName(FunctionName);
	if (!TestNotNull(TEXT("The compiled conversion function exists"), Function)) { return false; }
	const FStructProperty* IdParam = FindFProperty<FStructProperty>(Function, IdName);
	const FNameProperty* NameParam = FindFProperty<FNameProperty>(Function, NameResult);
	const FStrProperty* StringParam = FindFProperty<FStrProperty>(Function, StringResult);
	if (!TestTrue(TEXT("Compiled inputs and outputs have the expected types"), IdParam && NameParam && StringParam)) { return false; }

	UObject* Instance = NewObject<UObject>(GetTransientPackage(), Blueprint->GeneratedClass);
	for (const FName Value : { FName(TEXT("c0427")), FName() })
	{
		FStructOnScope Parameters(Function);
		uint8* Memory = Parameters.GetStructMemory();
		*IdParam->ContainerPtrToValuePtr<FRPGId>(Memory) = FRPGId(Value);
		Instance->ProcessEvent(Function, Memory);
		TestEqual(TEXT("RPG ID converts to its stored name"), NameParam->GetPropertyValue_InContainer(Memory), Value);
		TestEqual(TEXT("RPG ID converts to the name's string representation"), StringParam->GetPropertyValue_InContainer(Memory), Value.ToString());
	}
	return true;
}

#endif
