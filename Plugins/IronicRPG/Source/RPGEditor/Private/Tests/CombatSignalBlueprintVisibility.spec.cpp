// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Characters/CombatSignalSubsystem.h"
#include "BlueprintActionDatabase.h"
#include "BlueprintNodeSpawner.h"
#include "EdGraphSchema_K2.h"
#include "K2Node_GetSubsystem.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "UObject/UnrealType.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FCombatSignalBlueprintVisibilityTest, "IronicRPG.RPGEditor.CombatSignalBlueprintVisibility",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FCombatSignalBlueprintVisibilityTest::RunTest(const FString& Parameters)
{
	UClass* SignalClass = UCombatSignalSubsystem::StaticClass();
	TestFalse(TEXT("Internal signals are not an allowable Blueprint variable or subsystem menu type"),
		UEdGraphSchema_K2::IsAllowableBlueprintVariableType(SignalClass, true));
	int32 BlueprintFunctions = 0;
	for (TFieldIterator<UFunction> It(SignalClass, EFieldIteratorFlags::ExcludeSuper); It; ++It)
	{
		if (It->HasAnyFunctionFlags(FUNC_BlueprintCallable | FUNC_BlueprintEvent)) { ++BlueprintFunctions; }
	}
	TestEqual(TEXT("The hidden class has no custom Blueprint-callable functions or events"), BlueprintFunctions, 0);
	UEnum* SignalKind = FindObject<UEnum>(nullptr, TEXT("/Script/RPGCore.ECombatSignalKind"));
	TestTrue(TEXT("The signal kind enum remains usable by Blueprint selection contexts"),
		SignalKind && UEdGraphSchema_K2::IsAllowableBlueprintVariableType(SignalKind));
	UClass* CombatClass = LoadClass<UWorldSubsystem>(nullptr, TEXT("/Script/CombatSystem.CombatSubsystem"));
	if (!TestNotNull(TEXT("The public combat subsystem still loads"), CombatClass)) { return false; }
	TestTrue(TEXT("The public combat subsystem is still usable in Blueprint"),
		UEdGraphSchema_K2::IsAllowableBlueprintVariableType(CombatClass, true));

	FBlueprintActionDatabase& Database = FBlueprintActionDatabase::Get();
	Database.RefreshClassActions(UK2Node_GetSubsystem::StaticClass());
	const auto* Actions = Database.GetAllActions().Find(FObjectKey(UK2Node_GetSubsystem::StaticClass()));
	bool bSignalAction = false;
	bool bCombatAction = false;
	FClassProperty* CustomClass = FindFProperty<FClassProperty>(UK2Node_GetSubsystem::StaticClass(), TEXT("CustomClass"));
	if (!TestNotNull(TEXT("Subsystem nodes expose their serialized class for the audit"), CustomClass)) { return false; }
	if (Actions)
	{
		for (UBlueprintNodeSpawner* Spawner : *Actions)
		{
			UK2Node_GetSubsystem* Node = NewObject<UK2Node_GetSubsystem>();
			Spawner->CustomizeNodeDelegate.ExecuteIfBound(Node, true);
			UObject* Type = CustomClass->GetObjectPropertyValue_InContainer(Node);
			bSignalAction |= Type == SignalClass;
			bCombatAction |= Type == CombatClass;
		}
	}
	TestFalse(TEXT("Get Combat Signal Subsystem is absent from the actual action database"), bSignalAction);
	TestTrue(TEXT("Get Combat Subsystem remains in the actual action database"), bCombatAction);

	const auto Values = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(false)
		.CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).CreateFXSystem(false);
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
	GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
	UCombatSignalSubsystem* Signals = World->GetSubsystem<UCombatSignalSubsystem>();
	if (TestNotNull(TEXT("The C++ subsystem is still auto-created"), Signals))
	{
		AActor* Source = World->SpawnActor<AActor>();
		int32 Count = 0;
		const FDelegateHandle Handle = Signals->OnSignal.AddLambda([&Count](ECombatSignalKind, AActor*, AActor*) { ++Count; });
		TestTrue(TEXT("Native reports still work"), Signals->Report(ECombatSignalKind::AttackStarted, Source, nullptr));
		TestEqual(TEXT("Native observers still receive the signal once"), Count, 1);
		Signals->OnSignal.Remove(Handle);
	}
	World->DestroyWorld(false);
	GEngine->DestroyWorldContext(World);
	return true;
}
#endif
