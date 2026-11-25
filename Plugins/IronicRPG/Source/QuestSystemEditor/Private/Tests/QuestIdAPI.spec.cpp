// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "QuestAcceptAsyncAction.h"
#include "QuestSubsystem.h"
#include "Quest.h"
#include "Engine/Blueprint.h"
#include "GameFramework/Actor.h"
#include "EdGraph/EdGraph.h"
#include "EdGraphSchema_K2.h"
#include "K2Node_AsyncAction.h"
#include "K2Node_CallFunction.h"
#include "K2Node_CustomEvent.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "UObject/StrongObjectPtr.h"

namespace QuestIdAPITests
{
	UK2Node_AsyncAction* AddAcceptance(UEdGraph* Graph, FRPGId Id)
	{
		auto* Node = NewObject<UK2Node_AsyncAction>(Graph);
		Node->InitializeProxyFromFunction(UQuestAcceptAsyncAction::StaticClass()->FindFunctionByName(TEXT("AcceptQuest")));
		Node->CreateNewGuid(); Graph->AddNode(Node); Node->PostPlacedNewNode(); Node->AllocateDefaultPins();
		FString Value;
		FRPGId::StaticStruct()->ExportText(Value, &Id, nullptr, nullptr, PPF_None, nullptr);
		Graph->GetSchema()->TrySetDefaultValue(*Node->FindPinChecked(TEXT("QuestId")), Value);
		return Node;
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FQuestIdBlueprintNodeTest, "IronicRPG.Quest.Editor.IdAcceptanceBlueprintNode",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FQuestIdBlueprintNodeTest::RunTest(const FString&)
{
	TStrongObjectPtr<UBlueprint> Blueprint(FKismetEditorUtilities::CreateBlueprint(AActor::StaticClass(), GetTransientPackage(),
		MakeUniqueObjectName(GetTransientPackage(), UBlueprint::StaticClass(), TEXT("QuestIdNode")), BPTYPE_Normal,
		UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass(), TEXT("QuestIdNodeTest")));
	auto* Graph = Blueprint->UbergraphPages[0].Get();
	auto* Event = NewObject<UK2Node_CustomEvent>(Graph);
	Event->CustomFunctionName = TEXT("AcceptTestQuest");
	Event->CreateNewGuid(); Graph->AddNode(Event); Event->PostPlacedNewNode(); Event->AllocateDefaultPins();
	auto* Node = QuestIdAPITests::AddAcceptance(Graph, FRPGId(TEXT("q0000")));
	TestTrue(TEXT("Id node connects to an ordinary Blueprint event"), Graph->GetSchema()->TryCreateConnection(
		Event->FindPinChecked(UEdGraphSchema_K2::PN_Then), Node->FindPinChecked(UEdGraphSchema_K2::PN_Execute)));
	TestNotNull(TEXT("Deferred completion execution pin"), Node->FindPin(TEXT("Completed")));
	TestNotNull(TEXT("Accepted run output"), Node->FindPin(TEXT("Quest")));
	TestNotNull(TEXT("Acceptance state output"), Node->FindPin(TEXT("State")));
	TestNull(TEXT("No Quest Class input"), Node->FindPin(TEXT("QuestClass")));
	const TPair<FName, FName> Redirects[] = {
		{ TEXT("CancelQuestById"), TEXT("CancelQuest") }, { TEXT("GetActiveQuestById"), TEXT("GetActiveQuest") },
		{ TEXT("GetQuestStatusById"), TEXT("GetLatestQuestStatus") }, { TEXT("GetQuestHistoryById"), TEXT("GetQuestHistory") },
		{ TEXT("GetQuestCompletionCountById"), TEXT("GetQuestCompletionCount") }
	};
	for (const auto& Redirect : Redirects)
	{
		auto* Legacy = NewObject<UK2Node_CallFunction>(Graph);
		Legacy->FunctionReference.SetExternalMember(Redirect.Key, UQuestSubsystem::StaticClass());
		Legacy->CreateNewGuid(); Graph->AddNode(Legacy); Legacy->AllocateDefaultPins();
		const UFunction* Target = Legacy->GetTargetFunction();
		if (TestNotNull(TEXT("Old Id-only function resolves through engine redirect"), Target))
		{ TestEqual(TEXT("Redirect selects the canonical function"), Target->GetFName(), Redirect.Value); }
		TestNotNull(TEXT("Redirect keeps the Id input"), Legacy->FindPin(TEXT("QuestId")));
	}
	FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(Blueprint.Get());
	FKismetEditorUtilities::CompileBlueprint(Blueprint.Get());
	TestEqual(TEXT("Engine async node expansion compiles"), Blueprint->Status, BS_UpToDate);
	Blueprint->ClearFlags(RF_Standalone);
	return true;
}
#endif
