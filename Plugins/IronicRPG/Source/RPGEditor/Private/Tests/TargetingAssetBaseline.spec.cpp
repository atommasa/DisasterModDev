// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Engine/Blueprint.h"
#include "EdGraph/EdGraph.h"
#include "EdGraph/EdGraphPin.h"
#include "K2Node_CallFunction.h"
#include "Animation/AnimMontage.h"
#include "Abilities/AnimNotify_TriggerEffect.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FTargetingAssetBaseline, "IronicRPG.RPGEditor.Targeting.AssetBaseline",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FTargetingAssetBaseline::RunTest(const FString& Parameters)
{
	auto* Resolver = LoadObject<UBlueprint>(nullptr,
		TEXT("/IronicRPG/Abilities/Resolvers/AbilityTargetResolver_HitScan.AbilityTargetResolver_HitScan"));
	if (!TestNotNull(TEXT("Existing hit resolver loads without modification"), Resolver)) { return false; }
	TArray<UEdGraph*> Graphs = Resolver->UbergraphPages;
	Graphs.Append(Resolver->FunctionGraphs);
	for (UEdGraph* Graph : Graphs)
	{
		for (UEdGraphNode* Node : Graph->Nodes)
		{
			if (const auto* Call = Cast<UK2Node_CallFunction>(Node))
			{
				const FString Name = Call->FunctionReference.GetMemberName().ToString();
				if (Name.Contains(TEXT("Trace")) || Name.Contains(TEXT("Overlap")) || Name.Contains(TEXT("Timer")))
				{
					AddInfo(FString::Printf(TEXT("Resolver baseline: Graph=%s Function=%s"), *Graph->GetName(), *Name));
					for (const UEdGraphPin* Pin : Call->Pins)
					{
						if (!Pin->LinkedTo.IsEmpty())
						{
							AddInfo(FString::Printf(TEXT("  %s is connected; literal default is not a runtime value"), *Pin->PinName.ToString()));
						}
						else if (!Pin->DefaultValue.IsEmpty()) { AddInfo(FString::Printf(TEXT("  %s=%s"), *Pin->PinName.ToString(), *Pin->DefaultValue)); }
					}
				}
			}
		}
	}
	for (const TCHAR* Path : {
		TEXT("/Game/Characters/Mannequins/Animations/Quinn/MM_PressedAttack_1_Montage.MM_PressedAttack_1_Montage"),
		TEXT("/Game/Characters/Mannequins/Animations/Quinn/MM_PressedAttack_2_Montage.MM_PressedAttack_2_Montage") })
	{
		auto* Montage = LoadObject<UAnimMontage>(nullptr, Path);
		if (!TestNotNull(TEXT("Existing attack montage loads"), Montage)) { continue; }
		AddInfo(FString::Printf(TEXT("Montage baseline: %s Duration=%.3f RootMotion=%d"), Path, Montage->GetPlayLength(), Montage->HasRootMotion()));
		for (const FAnimNotifyEvent& Event : Montage->Notifies)
		{
			if (Event.NotifyStateClass || Event.Notify)
			{
				AddInfo(FString::Printf(TEXT("Notify: %s Start=%.3f Duration=%.3f"),
					*GetNameSafe(Event.NotifyStateClass ? static_cast<UObject*>(Event.NotifyStateClass) : Event.Notify), Event.GetTime(), Event.GetDuration()));
			}
		}
	}
	return true;
}
#endif
