// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Misc/AutomationTest.h"
#include "StateTree/StateTreeMeleeAttackTask.h"
#include "Characters/Components/CombatComponent.h"
#include "Characters/BaseCharacter.h"
#include "StateTree.h"
#include "StateTreeEditorData.h"
#include "Engine/Blueprint.h"
#include "AIController.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAttackTokenAssetWiring, "IronicRPG.RPGAI.StateTree.AttackTokenAssetWiring",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAttackTokenAssetWiring::RunTest(const FString& Parameters)
{
	UStateTree* Tree = LoadObject<UStateTree>(nullptr, TEXT("/Game/Characters/Enemies/AI/ST_Enemy.ST_Enemy"));
	if (!TestNotNull(TEXT("The production enemy tree loads"), Tree)) { return false; }
	UStateTreeEditorData* Editor = CastChecked<UStateTreeEditorData>(Tree->EditorData);
	UStateTreeState* TryMelee = nullptr;
	UStateTreeState* Melee = nullptr;
	TFunction<void(UStateTreeState*)> Walk = [&](UStateTreeState* State)
	{
		if (State->Name == TEXT("TryMelee")) { TryMelee = State; }
		if (State->Name == TEXT("Melee")) { Melee = State; }
		for (UStateTreeState* Child : State->Children) { Walk(Child); }
	};
	for (UStateTreeState* Root : Editor->SubTrees) { Walk(Root); }
	if (!TestNotNull(TEXT("The attack delay exists"), TryMelee) || !TestNotNull(TEXT("The attack state exists"), Melee)) { return false; }
	const FStateTreeEditorNode* Task = Melee->Tasks.FindByPredicate([](const FStateTreeEditorNode& Node)
	{
		return Node.Node.GetScriptStruct() == FStateTreeMeleeAttackTask::StaticStruct();
	});
	if (!TestNotNull(TEXT("The melee action exists"), Task)) { return false; }
	bool bGate = false;
	bool bRetry = false;
	for (const FStateTreeTransition& Transition : TryMelee->Transitions)
	{
		if (!Transition.bTransitionEnabled) { continue; }
		if (Transition.State.ID == Melee->ID)
		{
			for (const FStateTreeEditorNode& Node : Transition.Conditions)
			{
				if (Node.Node.GetScriptStruct() != FStateTreeAttackTokenAvailableCondition::StaticStruct()) { continue; }
				bGate = true;
				TestEqual(TEXT("Preview and execution use the same skill"), Node.Instance.Get<FStateTreeMeleeAbilityReadyInstanceData>().AbilityId,
					Task->Instance.Get<FStateTreeMeleeAttackInstanceData>().AbilityId);
				const bool bExplicit = Editor->GetPropertyEditorBindings()->FindBinding(FPropertyBindingPath(Node.ID, TEXT("AIController"))) != nullptr;
				TestTrue(TEXT("The preview has explicit or automatic Context binding"),
					bExplicit || Editor->FindContextData(AAIController::StaticClass(), TEXT("AIController")).IsValid());
			}
		}
		if (Transition.State.ID == TryMelee->ID && Transition.Priority == EStateTreeTransitionPriority::Low) { bRetry = true; }
	}
	TestTrue(TEXT("The completed delay checks the shared budget"), bGate);
	TestTrue(TEXT("The completed delay can wait again without getting stuck"), bRetry);
	// Combat installation is opt-in; OptionalCombatComponent tests the runtime Blueprint pool.
	return true;
}
#endif
