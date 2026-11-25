// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Misc/AutomationTest.h"
#include "StateTree.h"
#include "StateTreeEditorData.h"
#include "UObject/UnrealType.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FEnemyMeleeRecoveryWiring, "IronicRPG.RPGAI.StateTree.EnemyMeleeRecoveryWiring",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FEnemyMeleeRecoveryWiring::RunTest(const FString& Parameters)
{
	UStateTree* Tree = LoadObject<UStateTree>(nullptr, TEXT("/Game/Characters/Enemies/AI/ST_Enemy.ST_Enemy"));
	if (!TestNotNull(TEXT("The enemy tree loads"), Tree)) { return false; }
	UStateTreeEditorData* Editor = Cast<UStateTreeEditorData>(Tree->EditorData);
	if (!TestNotNull(TEXT("The enemy editor data loads"), Editor)) { return false; }
	UStateTreeState* Melee = nullptr;
	UStateTreeState* Search = nullptr;
	TFunction<void(UStateTreeState*)> Walk = [&](UStateTreeState* State)
	{
		if (State->Name == TEXT("Melee")) { Melee = State; }
		if (State->Name == TEXT("Search")) { Search = State; }
		for (UStateTreeState* Child : State->Children) { Walk(Child); }
	};
	for (UStateTreeState* Root : Editor->SubTrees) { Walk(Root); }
	if (!TestNotNull(TEXT("Melee state exists"), Melee) || !TestNotNull(TEXT("Search state exists"), Search)) { return false; }
	bool bSearch = false;
	bool bPositioning = false;
	for (const FStateTreeTransition& Transition : Melee->Transitions)
	{
		if (!Transition.bTransitionEnabled || Transition.Trigger != EStateTreeTransitionTrigger::OnStateFailed) { continue; }
		const bool bToSearch = Transition.State.Name == TEXT("Search");
		const bool bToPositioning = Transition.State.Name == TEXT("FindTargetToChase");
		if (!bToSearch && !bToPositioning) { continue; }
		if (!TestEqual(TEXT("Melee failure routes by target validity"), Transition.Conditions.Num(), 1)) { continue; }
		const FStateTreeEditorNode& Condition = Transition.Conditions[0];
		UObject* Instance = Condition.InstanceObject;
		if (!TestNotNull(TEXT("The target condition has an instance"), Instance)) { continue; }
		TestTrue(TEXT("The route uses the engagement-target condition"), Instance->GetClass()->GetName().Contains(TEXT("STC_HasEngagementTarget")));
		FBoolProperty* Invert = FindFProperty<FBoolProperty>(Instance->GetClass(), TEXT("Invert"));
		if (!TestNotNull(TEXT("The target condition exposes inversion"), Invert)) { continue; }
		TestEqual(TEXT("Only missing targets go to Search"), Invert->GetPropertyValue_InContainer(Instance), bToSearch);
		TestNotNull(TEXT("The target condition binds the live controller"),
			Editor->GetPropertyEditorBindings()->FindBinding(FPropertyBindingPath(Condition.ID, TEXT("AIController"))));
		bSearch |= bToSearch;
		bPositioning |= bToPositioning;
	}
	TestTrue(TEXT("Missing targets can enter Search"), bSearch);
	TestTrue(TEXT("Interrupted attacks with a target can return to positioning"), bPositioning);
	return true;
}
#endif
