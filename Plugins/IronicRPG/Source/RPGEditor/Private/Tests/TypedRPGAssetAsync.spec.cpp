// Copyright Ironic Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "RPGIdGraphPin.h"
#include "Tests/RPGAssetAsyncTestActor.h"

#include "Assets/LoadRPGAssetAsync.h"
#include "Assets/RPGAssetLibrary.h"
#include "BlueprintActionDatabase.h"
#include "BlueprintFunctionNodeSpawner.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Engine/World.h"
#include "K2Node_AsyncAction.h"
#include "K2Node_CallFunction.h"
#include "K2Node_CustomEvent.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "NodeFactory.h"
#include "UObject/StructOnScope.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTypedRPGAssetAsyncTest, "IronicRPG.RPGEditor.TypedRPGAssetAsync",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FTypedRPGAssetAsyncTest::RunTest(const FString&)
{
	const FRPGId ItemId(TEXT("i0001"));
	auto* Item = Cast<UItemAsset>(URPGAssetLibrary::LoadAssetByRPGId(ItemId));
	if (!TestNotNull(TEXT("The item fixture is available"), Item)) { return false; }

	UClass* NodeClass = FindObject<UClass>(nullptr, TEXT("/Script/RPGGraphEditor.K2Node_LoadRPGAssets"));
	if (!TestNotNull(TEXT("The typed async node is loaded"), NodeClass)) { return false; }
	UClass* QuestClass = FindObject<UClass>(nullptr, TEXT("/Script/QuestSystemRuntime.Quest"));
	if (!TestNotNull(TEXT("The native Quest class is available"), QuestClass)) { return false; }
	auto* QuestBlueprint = FKismetEditorUtilities::CreateBlueprint(QuestClass, GetTransientPackage(),
		MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), TEXT("AsyncQuestClassTest")), BPTYPE_Normal,
		UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
	UClass* GeneratedQuestClass = QuestBlueprint ? QuestBlueprint->GeneratedClass.Get() : nullptr;
	if (!TestNotNull(TEXT("The Quest Blueprint subclass was created"), GeneratedQuestClass)) { return false; }

	const TArray<UClass*> Choices = SRPGAsyncAssetClassGraphPin::GetAssetClassChoices();
	TestTrue(TEXT("Registered native Quest and Item families appear in the picker"), Choices.Contains(QuestClass) &&
		Choices.Contains(UItemAsset::StaticClass()));
	TestFalse(TEXT("Quest Blueprint subclasses are absent from the picker"), Choices.ContainsByPredicate([QuestClass](const UClass* Class)
	{
		return Class != QuestClass && Class->IsChildOf(QuestClass);
	}));

	auto* Blueprint = FKismetEditorUtilities::CreateBlueprint(ARPGAssetAsyncTestActor::StaticClass(), GetTransientPackage(),
		MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), TEXT("TypedAssetAsyncTest")), BPTYPE_Normal,
		UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass());
	UEdGraph* Graph = FBlueprintEditorUtils::FindEventGraph(Blueprint);
	const auto* Schema = GetDefault<UEdGraphSchema_K2>();

	const auto AddPath = [&](FName EventName, UFunction* Factory, FName IdPin, FName AssetPin, FName CompletedPin, UFunction* RecordFunction, bool bBatch)
	{
		const UBlueprintFunctionNodeSpawner* FactoryAction = nullptr;
		for (const auto& Entry : FBlueprintActionDatabase::Get().GetAllActions())
		{
			for (const UBlueprintNodeSpawner* Spawner : Entry.Value)
			{
				const auto* Candidate = Cast<UBlueprintFunctionNodeSpawner>(Spawner);
				if (Candidate && Candidate->NodeClass == NodeClass && Candidate->GetFunction() == Factory)
				{
					FactoryAction = Candidate;
					break;
				}
			}
			if (FactoryAction) { break; }
		}
		if (!TestNotNull(TEXT("The dedicated async action is registered in Blueprint search"), FactoryAction)) { return false; }

		FGraphNodeCreator<UK2Node_CustomEvent> EventCreator(*Graph);
		auto* Event = EventCreator.CreateNode();
		Event->CustomFunctionName = EventName;
		EventCreator.Finalize();
		FEdGraphPinType IdType;
		IdType.PinCategory = UEdGraphSchema_K2::PC_Struct;
		IdType.PinSubCategoryObject = FRPGId::StaticStruct();
		IdType.ContainerType = bBatch ? EPinContainerType::Array : EPinContainerType::None;
		auto* Input = Event->CreateUserDefinedPin(IdPin, IdType, EGPD_Output);

		auto* Action = NewObject<UK2Node_AsyncAction>(Graph, NodeClass);
		FactoryAction->CustomizeNodeDelegate.ExecuteIfBound(Action, false);
		Graph->AddNode(Action);
		Action->CreateNewGuid();
		Action->AllocateDefaultPins();
		UEdGraphPin* ClassPin = Action->FindPinChecked(TEXT("AssetClass"), EGPD_Input);
		const auto Picker = FNodeFactory::CreatePinWidget(ClassPin);
		TestTrue(TEXT("The async Asset Class pin uses the RPG family picker"), Picker &&
			Picker->GetType() == TEXT("SRPGAsyncAssetClassGraphPin"));

		// The batch adapter has the same class parameter but is an ordinary function call.
		auto* Adapter = NewObject<UK2Node_CallFunction>(Graph);
		Adapter->SetFromFunction(ULoadRPGAssetsAsync::StaticClass()->FindFunctionByName(
			GET_FUNCTION_NAME_CHECKED(ULoadRPGAssetsAsync, TypeLoadedAssets)));
		Adapter->AllocateDefaultPins();
		const auto OrdinaryPicker = FNodeFactory::CreatePinWidget(Adapter->FindPinChecked(TEXT("AssetClass"), EGPD_Input));
		TestTrue(TEXT("An ordinary Asset Class pin of the same type keeps the stock picker"), OrdinaryPicker &&
			OrdinaryPicker->GetType() == TEXT("SGraphPinClass"));

		auto* TypedOutput = Action->FindPinChecked(AssetPin, EGPD_Output);
		Schema->TrySetDefaultObject(*ClassPin, GeneratedQuestClass);
		TestTrue(TEXT("An existing Quest Blueprint class still types the async output"),
			TypedOutput->PinType.PinSubCategoryObject == GeneratedQuestClass);
		Schema->TrySetDefaultObject(*ClassPin, nullptr);
		TestTrue(TEXT("None restores the generic RPG asset output"), TypedOutput->PinType.PinSubCategoryObject == URPGPrimaryAsset::StaticClass());
		Schema->TrySetDefaultObject(*ClassPin, UItemAsset::StaticClass());
		TestTrue(TEXT("An Item class sets the output class and container"),
			TypedOutput->PinType.PinSubCategoryObject == UItemAsset::StaticClass() && TypedOutput->PinType.IsArray() == bBatch);

		FGraphNodeCreator<UK2Node_CallFunction> RecordCreator(*Graph);
		auto* Record = RecordCreator.CreateNode();
		Record->SetFromFunction(RecordFunction);
		RecordCreator.Finalize();
		bool bConnected = Schema->TryCreateConnection(Event->FindPinChecked(UEdGraphSchema_K2::PN_Then), Action->GetExecPin()) &&
			Schema->TryCreateConnection(Input, Action->FindPinChecked(IdPin, EGPD_Input)) &&
			Schema->TryCreateConnection(Action->FindPinChecked(CompletedPin), Record->GetExecPin()) &&
			Schema->TryCreateConnection(TypedOutput, Record->FindPinChecked(bBatch ? TEXT("Assets") : TEXT("Asset")));
		if (bBatch)
		{
			bConnected &= Schema->TryCreateConnection(Action->FindPinChecked(TEXT("FailedIds")), Record->FindPinChecked(TEXT("FailedIds")));
		}
		else
		{
			bConnected &= Schema->TryCreateConnection(Action->FindPinChecked(TEXT("OnFailure")), Record->GetExecPin());
		}
		Action->ReconstructNode();
		bConnected &= Action->FindPinChecked(AssetPin, EGPD_Output)->LinkedTo.Num() == 1;
		return TestTrue(TEXT("The typed result connects directly to a typed function input"), bConnected);
	};

	UClass* ObserverClass = ARPGAssetAsyncTestActor::StaticClass();
	if (!AddPath(TEXT("RunSingle"), ULoadRPGAssetAsync::StaticClass()->FindFunctionByName(TEXT("LoadRPGAssetByIdAsync")),
		TEXT("Id"), TEXT("LoadedAsset"), TEXT("OnSuccess"), ObserverClass->FindFunctionByName(TEXT("RecordItem")), false) ||
		!AddPath(TEXT("RunBatch"), ULoadRPGAssetsAsync::StaticClass()->FindFunctionByName(TEXT("LoadRPGAssetsByIdsAsync")),
		TEXT("Ids"), TEXT("LoadedAssets"), TEXT("OnCompleted"), ObserverClass->FindFunctionByName(TEXT("RecordBatch")), true))
	{
		return false;
	}
	FKismetEditorUtilities::CompileBlueprint(Blueprint);
	if (!TestTrue(TEXT("The Blueprint compiles with both typed outputs"),
		Blueprint->Status == BS_UpToDate || Blueprint->Status == BS_UpToDateWithWarnings)) { return false; }

	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	World->InitializeActorsForPlay(FURL());
	auto* Actor = World->SpawnActor<ARPGAssetAsyncTestActor>(Blueprint->GeneratedClass.Get());
	UFunction* Single = Actor->FindFunction(TEXT("RunSingle"));
	UFunction* Batch = Actor->FindFunction(TEXT("RunBatch"));
	FStructOnScope SingleArgs(Single);
	auto* Id = FindFProperty<FStructProperty>(Single, TEXT("Id"))->ContainerPtrToValuePtr<FRPGId>(SingleArgs.GetStructMemory());
	*Id = {};
	Actor->ProcessEvent(Single, SingleArgs.GetStructMemory());
	*Id = ItemId;
	Actor->ProcessEvent(Single, SingleArgs.GetStructMemory());
	TestTrue(TEXT("Two executions of a single node produce independent callbacks"),
		Actor->Items.Num() == 2 && Actor->Items[0] == nullptr && Actor->Items[1] == Item);

	FStructOnScope BatchArgs(Batch);
	auto* Ids = FindFProperty<FArrayProperty>(Batch, TEXT("Ids"))->ContainerPtrToValuePtr<TArray<FRPGId>>(BatchArgs.GetStructMemory());
	const FRPGId MissingId(TEXT("i9999"));
	*Ids = {ItemId, {}, MissingId, ItemId};
	Actor->ProcessEvent(Batch, BatchArgs.GetStructMemory());
	TestTrue(TEXT("The typed batch returns duplicate successful assets in order"), Actor->BatchCount == 1 &&
		Actor->Batch.Num() == 2 && Actor->Batch[0] == Item && Actor->Batch[1] == Item);
	TestTrue(TEXT("The batch identifies every unresolved ID"), Actor->MissingIds == TArray<FRPGId>({ {}, MissingId }));
	return true;
}
#endif
