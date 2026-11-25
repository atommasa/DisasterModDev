// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Characters/BaseCharacter.h"
#include "Characters/Components/CombatComponent.h"
#include "Characters/Components/CharacterAbilitySystemComponent.h"
#include "Characters/Attributes/CombatAttributeSet.h"
#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Engine/SimpleConstructionScript.h"
#include "Engine/SCS_Node.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/AutomationTest.h"
#include "UObject/StrongObjectPtr.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOptionalCombatComponentTest, "IronicRPG.RPGEditor.OptionalCombatComponent",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FOptionalCombatComponentTest::RunTest(const FString& Parameters)
{
	const auto Values = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(true)
		.CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).CreateFXSystem(false);
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
	GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
	World->InitializeActorsForPlay(FURL());

	const FString Name = TEXT("OptionalCombat_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	UPackage* Package = CreatePackage(*(TEXT("/Temp/") + Name));
	Package->SetFlags(RF_Transient);
	TStrongObjectPtr<UBlueprint> Blueprint(FKismetEditorUtilities::CreateBlueprint(ABaseCharacter::StaticClass(), Package,
		FName(*Name), BPTYPE_Normal, UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass()));
	if (!TestNotNull(TEXT("A temporary character Blueprint can be created"), Blueprint.Get()))
	{
		World->DestroyWorld(false);
		GEngine->DestroyWorldContext(World);
		return false;
	}
	USCS_Node* Node = Blueprint->SimpleConstructionScript->CreateNode(UCombatComponent::StaticClass(), TEXT("OptionalCombat"));
	Blueprint->SimpleConstructionScript->AddNode(Node);
	FKismetEditorUtilities::CompileBlueprint(Blueprint.Get());
	TestTrue(TEXT("The optional-component Blueprint compiles"), Blueprint->Status != BS_Error);

	for (bool bInstallCombat : { false, true })
	{
		UClass* CharacterClass = bInstallCombat ? Blueprint->GeneratedClass.Get() : ABaseCharacter::StaticClass();
		ABaseCharacter* Character = World->SpawnActorDeferred<ABaseCharacter>(CharacterClass, FTransform::Identity,
			nullptr, nullptr, ESpawnActorCollisionHandlingMethod::AlwaysSpawn);
		Character->PrepareForSubsystemSpawn(false);
		Character->AttributeSets.Add(UCombatAttributeSet::StaticClass());
		Character->FinishSpawning(FTransform::Identity);
		TArray<UCombatComponent*> Components;
		Character->GetComponents(Components);
		TestEqual(TEXT("Only the Blueprint with explicit installation owns a combat component"), Components.Num(), bInstallCombat ? 1 : 0);
		TestEqual(TEXT("The existing property caches the discovered component"), Character->CombatComponent.Get(),
			bInstallCombat && !Components.IsEmpty() ? Components[0] : nullptr);
		const UCombatAttributeSet* Attributes = Character->AbilitySystemComponent->GetSet<UCombatAttributeSet>();
		if (!TestNotNull(TEXT("Combat attributes can be initialized with or without a combat component"), Attributes)) { continue; }
		UCombatAttributeSet* MutableAttributes = const_cast<UCombatAttributeSet*>(Attributes);
		if (bInstallCombat && Character->CombatComponent)
		{
			UCombatComponent* Combat = Character->CombatComponent;
			TestTrue(TEXT("The explicitly installed target provides a positive token pool"), Combat->GetAvailableCombatTokens() > 0);
			TestTrue(TEXT("Death routes to the Blueprint component"), Attributes->OnOutOfHealth.IsBoundToObject(Combat));
			TestTrue(TEXT("Revive routes to the Blueprint component"), Attributes->OnRevive.IsBoundToObject(Combat));
			TestTrue(TEXT("Damage routes to the Blueprint component"), Attributes->OnTakeDamage.IsBoundToObject(Combat));
			MutableAttributes->OnTakeDamage.Broadcast(FAttributeEventContext());
			TestTrue(TEXT("The installed component receives hit reactions"), Combat->IsHitReactionRequested());
			MutableAttributes->OnOutOfHealth.Broadcast(FAttributeEventContext());
			TestTrue(TEXT("The installed component receives death requests"), Combat->IsDeathRequested());
		}
		else
		{
			TestFalse(TEXT("No death handler is bound without combat"), Attributes->OnOutOfHealth.IsBound());
			TestFalse(TEXT("No revive handler is bound without combat"), Attributes->OnRevive.IsBound());
			TestFalse(TEXT("No damage handler is bound without combat"), Attributes->OnTakeDamage.IsBound());
			MutableAttributes->OnTakeDamage.Broadcast(FAttributeEventContext());
			MutableAttributes->OnOutOfHealth.Broadcast(FAttributeEventContext());
			MutableAttributes->OnRevive.Broadcast(FAttributeEventContext());
			TestNull(TEXT("Events never auto-install the component"), Character->FindComponentByClass<UCombatComponent>());
		}
	}
	World->DestroyWorld(false);
	GEngine->DestroyWorldContext(World);
	return true;
}
#endif
