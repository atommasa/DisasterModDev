// Copyright Ironic Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "../PartyAttributeSet.h"

#include "Abilities/RPGAbilitySystemComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Player/RPGPlayerState.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPartyPlayerStateAttributesTest, "DisasterModDev.PlayerState.PartyAttributes",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FPartyPlayerStateAttributesTest::RunTest(const FString& Parameters)
{
	const auto Values = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(false)
		.CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).CreateFXSystem(false);
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
	GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
	World->InitializeActorsForPlay(FURL());

	ARPGPlayerState* PlayerState = World->SpawnActorDeferred<ARPGPlayerState>(ARPGPlayerState::StaticClass(), FTransform::Identity);
	PlayerState->AttributeSets = { nullptr, URPGAttributeSet::StaticClass(), UPartyAttributeSet::StaticClass(), UPartyAttributeSet::StaticClass() };
	PlayerState->FinishSpawning(FTransform::Identity);

	UAbilitySystemComponent* ASC = PlayerState->GetAbilitySystemComponent();
	if (TestNotNull(TEXT("The PlayerState provides a GAS component"), ASC))
	{
		TestEqual(TEXT("PlayerState owns the ASC"), ASC->GetOwnerActor(), static_cast<AActor*>(PlayerState));
		TestEqual(TEXT("PlayerState is the ASC avatar"), ASC->GetAvatarActor(), static_cast<AActor*>(PlayerState));
		TestEqual(TEXT("Invalid and duplicate entries are skipped"), ASC->GetSpawnedAttributes().Num(), 1);

		const UPartyAttributeSet* Attributes = ASC->GetSet<UPartyAttributeSet>();
		if (TestNotNull(TEXT("Configured party attributes are registered"), Attributes))
		{
			const FGameplayAttribute Prelude = UPartyAttributeSet::GetPreludeAttribute();
			const FGameplayAttribute MaxPrelude = UPartyAttributeSet::GetMaxPreludeAttribute();
			TestEqual(TEXT("The set is owned by the PlayerState"), Attributes->GetOuter(), static_cast<UObject*>(PlayerState));
			TestEqual(TEXT("MaxPrelude is the project's clamp attribute for Prelude"), URPGAttributeSet::GetMaxClampAttributeFor(Prelude), MaxPrelude);
			TestEqual(TEXT("Default Prelude starts empty"), ASC->GetNumericAttribute(Prelude), 0.0f);
			TestEqual(TEXT("Default MaxPrelude is 100"), ASC->GetNumericAttribute(MaxPrelude), 100.0f);

			ASC->ApplyModToAttribute(Prelude, EGameplayModOp::Additive, 130.0f);
			TestEqual(TEXT("An instant gain clamps the base to the cap"), ASC->GetNumericAttributeBase(Prelude), 100.0f);

			ASC->SetNumericAttributeBase(MaxPrelude, 40.0f);
			TestEqual(TEXT("A permanent reduction clamps base Prelude"), ASC->GetNumericAttributeBase(Prelude), 40.0f);
			ASC->SetNumericAttributeBase(Prelude, -1.0f);
			TestEqual(TEXT("Prelude cannot go below zero"), ASC->GetNumericAttribute(Prelude), 0.0f);
			ASC->SetNumericAttributeBase(MaxPrelude, -5.0f);
			TestEqual(TEXT("MaxPrelude cannot go below zero"), ASC->GetNumericAttribute(MaxPrelude), 0.0f);
		}
	}

	UClass* BlueprintClass = LoadClass<ARPGPlayerState>(nullptr, TEXT("/Game/BP_RPGPlayerState.BP_RPGPlayerState_C"));
	if (TestNotNull(TEXT("The project PlayerState Blueprint derives from ARPGPlayerState"), BlueprintClass))
	{
		ARPGPlayerState* BlueprintState = World->SpawnActor<ARPGPlayerState>(BlueprintClass);
		if (TestNotNull(TEXT("The configured PlayerState Blueprint spawns"), BlueprintState))
		{
			TArray<URPGAbilitySystemComponent*> Components;
			BlueprintState->GetComponents(Components);
			TestEqual(TEXT("The Blueprint retains exactly one ASC"), Components.Num(), 1);
			if (Components.Num() == 1)
			{
				TestTrue(TEXT("The original Blueprint ASC is reused"), Components[0]->CreationMethod == EComponentCreationMethod::SimpleConstructionScript);
				TestEqual(TEXT("GAS resolves the original ASC"), BlueprintState->GetAbilitySystemComponent(), static_cast<UAbilitySystemComponent*>(Components[0]));
				TestNotNull(TEXT("The project Blueprint configures the party set"), Components[0]->GetSet<UPartyAttributeSet>());
			}
		}
	}

	World->DestroyWorld(false);
	GEngine->DestroyWorldContext(World);
	return true;
}
#endif
