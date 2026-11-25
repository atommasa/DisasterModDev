// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Engine/Blueprint.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphNode.h"
#include "EdGraph/EdGraphPin.h"
#include "EdGraphSchema_K2.h"
#include "K2Node_BaseAsyncTask.h"
#include "K2Node_CallFunction.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeleeMontageLifecycle, "IronicRPG.RPGEditor.MeleeMontageLifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMeleeMontageLifecycle::RunTest(const FString& Parameters)
{
	UBlueprint* Blueprint = LoadObject<UBlueprint>(nullptr, TEXT("/Game/Abilities/GameplayAbilities/GA_Test.GA_Test"));
	if (!TestNotNull(TEXT("The production melee ability loads"), Blueprint)) { return false; }
	bool bFoundInterrupt = false;
	for (UEdGraph* Graph : Blueprint->UbergraphPages)
	{
		for (UEdGraphNode* Node : Graph->Nodes)
		{
			for (UEdGraphPin* Pin : Node->Pins)
			{
				if (Pin->Direction != EGPD_Output || Pin->PinType.PinCategory != TEXT("exec")) { continue; }
				if (Pin->PinName != TEXT("OnInterrupted") && Pin->PinName != TEXT("OnCancelled")) { continue; }
				bFoundInterrupt = true;
				TArray<UEdGraphNode*> Pending;
				for (UEdGraphPin* Link : Pin->LinkedTo) { Pending.Add(Link->GetOwningNode()); }
				TSet<UEdGraphNode*> Visited;
				bool bEnds = false;
				while (!Pending.IsEmpty())
				{
					UEdGraphNode* Current = Pending.Pop();
					if (Visited.Contains(Current)) { continue; }
					Visited.Add(Current);
					if (UK2Node_CallFunction* Call = Cast<UK2Node_CallFunction>(Current))
					{
						const FName Function = Call->FunctionReference.GetMemberName();
						bEnds |= Function == TEXT("K2_CancelAbility") || Function == TEXT("K2_EndAbility");
					}
					for (UEdGraphPin* Output : Current->Pins)
					{
						if (Output->Direction != EGPD_Output || Output->PinType.PinCategory != TEXT("exec")) { continue; }
						for (UEdGraphPin* Link : Output->LinkedTo) { Pending.Add(Link->GetOwningNode()); }
					}
				}
				TestTrue(FString::Printf(TEXT("%s must end or cancel GAS after its montage stops"), *Pin->PinName.ToString()), bEnds);
			}
		}
	}
	TestTrue(TEXT("The melee montage exposes interruption paths"), bFoundInterrupt);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMeleeComboBranches, "IronicRPG.RPGEditor.MeleeComboBranches",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FMeleeComboBranches::RunTest(const FString&)
{
	const auto* Blueprint = LoadObject<UBlueprint>(nullptr, TEXT("/Game/Abilities/GameplayAbilities/GA_Test.GA_Test"));
	if (!TestNotNull(TEXT("Production melee ability"), Blueprint)) { return false; }

	for (const UEdGraph* Graph : Blueprint->UbergraphPages)
	{
		for (const UEdGraphNode* Node : Graph->Nodes)
		{
			const auto* Light = Node->FindPin(TEXT("Input.NormalAttack"), EGPD_Output);
			const auto* Heavy = Node->FindPin(TEXT("Input.NormalAttack_Heavy"), EGPD_Output);
			if (!Light || !Heavy) { continue; }

			for (const UEdGraphPin* Case : { Light, Heavy })
			{
				const auto* Exec = Case->LinkedTo.Num() == 1 ? Case->LinkedTo[0] : nullptr;
				const auto* Task = Exec ? Cast<UK2Node_BaseAsyncTask>(Exec->GetOwningNode()) : nullptr;
				const auto* Index = Task ? Task->FindPin(TEXT("Index"), EGPD_Input) : nullptr;
				TestTrue(FString::Printf(TEXT("%s starts its replacement phase"), *Case->PinName.ToString()),
					Task && Exec->PinName == UEdGraphSchema_K2::PN_Execute && GetFNameSafe(Task->GetFactoryFunction()) == TEXT("PlayPhaseAndWaitProxy")
					&& Index && Index->DefaultValue == (Case == Light ? TEXT("1") : TEXT("0")));
			}
			return !HasAnyErrors();
		}
	}

	AddError(TEXT("GA_Test must handle both supported combo input tags"));
	return false;
}
#endif
