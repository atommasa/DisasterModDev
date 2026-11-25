// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS
#include "Characters/Components/CharacterAbilitySystemComponent.h"
#include "Controllers/BaseControlComponent.h"
#include "EdGraph/EdGraph.h"
#include "EdGraphSchema_K2.h"
#include "Engine/Blueprint.h"
#include "Engine/SCS_Node.h"
#include "Engine/SimpleConstructionScript.h"
#include "InputAction.h"
#include "InputTriggers.h"
#include "K2Node_CallFunction.h"
#include "Misc/AutomationTest.h"
#include "UObject/UnrealType.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FControllerAbilityInputBindingsTest, "IronicRPG.RPGEditor.Controller.AbilityInputBindings",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FControllerAbilityInputBindingsTest::RunTest(const FString&)
{
	auto* Blueprint = LoadObject<UBlueprint>(nullptr, TEXT("/Game/BP_Controller.BP_Controller"));
	if (!TestNotNull(TEXT("Controller Blueprint"), Blueprint) || !Blueprint->SimpleConstructionScript || !Blueprint->GeneratedClass) { return false; }

	const auto* Property = FindFProperty<FArrayProperty>(UBaseControlComponent::StaticClass(), TEXT("AdditionalInputActions"));
	const TArray<FAdditionalInputData>* Bindings = nullptr;
	for (const USCS_Node* Node : Blueprint->SimpleConstructionScript->GetAllNodes())
	{
		if (Node->GetVariableName() == TEXT("CharacterControl") && Node->ComponentTemplate->IsA<UBaseControlComponent>())
		{
			Bindings = Property->ContainerPtrToValuePtr<TArray<FAdditionalInputData>>(Node->ComponentTemplate);
			break;
		}
	}
	if (!TestNotNull(TEXT("Character Control bindings"), Bindings)) { return false; }

	auto FindGraph = [Blueprint](FName Name) -> UEdGraph*
	{
		for (UEdGraph* Graph : Blueprint->FunctionGraphs) { if (Graph->GetFName() == Name) { return Graph; } }
		return nullptr;
	};
	auto FindCall = [](const UEdGraph* Graph, FName Name) -> const UK2Node_CallFunction*
	{
		if (!Graph) { return nullptr; }
		for (const UEdGraphNode* Node : Graph->Nodes)
		{
			if (const auto* Call = Cast<UK2Node_CallFunction>(Node); Call && Call->FunctionReference.GetMemberName() == Name) { return Call; }
		}
		return nullptr;
	};

	const FName Pressed = GET_FUNCTION_NAME_CHECKED(URPGAbilitySystemComponent, AbilityInputTagPressed);
	const FName Released = GET_FUNCTION_NAME_CHECKED(URPGAbilitySystemComponent, AbilityInputTagReleased);
	struct FExpectedBinding
	{
		FName ActionName;
		FName Callback;
		ETriggerEvent Phase;
	};
	const FExpectedBinding Expected[] = {
		{ TEXT("IA_NormalAttack"), TEXT("OnInputTriggered_NormalAttack"), ETriggerEvent::Completed },
		{ TEXT("IA_NormalAttack_Heavy"), TEXT("OnInputTriggered_NormalAttack_Heavy"), ETriggerEvent::Triggered },
		{ TEXT("IA_CastEquippedAbility"), TEXT("OnInputTriggered_CastEquippedAbility"), ETriggerEvent::Started }
	};
	for (const FExpectedBinding& Entry : Expected)
	{
		const FString Name = Entry.ActionName.ToString();
		const FAdditionalInputData* Binding = nullptr;
		int32 Count = 0;
		for (const FAdditionalInputData& Candidate : *Bindings)
		{
			if (Candidate.InputAction && Candidate.InputAction->GetFName() == Entry.ActionName)
			{
				++Count;
				if (Candidate.TriggerEvent == Entry.Phase) { Binding = &Candidate; }
			}
		}
		TestEqual(Name + TEXT(" has one binding"), Count, 1);
		if (!TestNotNull(Name + TEXT(" uses the expected phase"), Binding)) { continue; }
		TestEqual(Name + TEXT(" targets the expected callback"), Binding->OnInputTriggered.GetMemberName(), Entry.Callback);
		TestNotNull(Name + TEXT(" resolves on the generated Controller"), Binding->OnInputTriggered.ResolveMember<UFunction>(Blueprint->GeneratedClass));

		if (Entry.ActionName == TEXT("IA_NormalAttack_Heavy"))
		{
			TestTrue(TEXT("Heavy attack uses a one-shot Hold on its Input Action"), Binding->InputAction->Triggers.ContainsByPredicate([](const UInputTrigger* Trigger)
			{
				if (!Trigger || Trigger->GetClass()->GetFName() != TEXT("InputTriggerHold")) { return false; }
				const auto* OneShot = FindFProperty<FBoolProperty>(Trigger->GetClass(), TEXT("bIsOneShot"));
				const auto* Threshold = FindFProperty<FFloatProperty>(Trigger->GetClass(), TEXT("HoldTimeThreshold"));
				return OneShot && OneShot->GetPropertyValue_InContainer(Trigger) && Threshold && Threshold->GetPropertyValue_InContainer(Trigger) > 0.f;
			}));
		}

		const auto* Graph = FindGraph(Entry.Callback);
		const auto* Press = FindCall(Graph, Pressed);
		const auto* Release = FindCall(Graph, Released);
		const bool bHasPress = TestNotNull(Name + TEXT(" emits a press"), Press);
		const bool bHasRelease = TestNotNull(Name + TEXT(" emits a release"), Release);
		if (!bHasPress || !bHasRelease) { continue; }
		const auto* Then = Press->FindPin(UEdGraphSchema_K2::PN_Then);
		TestTrue(Name + TEXT(" immediately releases in the same callback"), Then && Then->LinkedTo.Contains(Release->GetExecPin()));
		for (const FName PinName : { UEdGraphSchema_K2::PN_Self, FName(TEXT("InputTag")) })
		{
			const auto* PressPin = Press->FindPin(PinName);
			const auto* ReleasePin = Release->FindPin(PinName);
			TestTrue(Name + TEXT(" shares the release source for ") + PinName.ToString(), PressPin && ReleasePin
				&& PressPin->LinkedTo == ReleasePin->LinkedTo && PressPin->DefaultValue == ReleasePin->DefaultValue);
		}
	}
	return !HasAnyErrors();
}
#endif
