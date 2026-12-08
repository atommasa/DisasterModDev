// Copyright Ironic Studio. All Rights Reserved.

#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Abilities/RPGAbilitySystemComponent.h"
#include "Abilities/GameplayAbility.h"
#include "AbilitySystemBlueprintLibrary.h"
#include "ComponentTypeRegistry.h"
#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Engine/Engine.h"
#include "Engine/SimpleConstructionScript.h"
#include "Engine/World.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Misc/AutomationTest.h"
#include "SComponentClassCombo.h"
#include "UObject/StrongObjectPtr.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FRPGAbilitySystemComponentBlueprintTest, "IronicRPG.RPGEditor.AbilitySystemComponent.BlueprintActor",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FRPGAbilitySystemComponentBlueprintTest::RunTest(const FString& Parameters)
{
	UClass* ComponentClass = URPGAbilitySystemComponent::StaticClass();
	if (!TestTrue(TEXT("RPG ASC passes the Add Component eligibility check"),
		FKismetEditorUtilities::IsClassABlueprintSpawnableComponent(ComponentClass))) { return false; }

	// The picker registry fills its component list on the next editor tick.
	TArray<FComponentClassComboEntryPtr>* PickerEntries = nullptr;
	FComponentTypeRegistry::Get().SubscribeToComponentList(PickerEntries);
	ADD_LATENT_AUTOMATION_COMMAND(FDelayedFunctionLatentCommand([this, ComponentClass, PickerEntries]()
	{
		TestTrue(TEXT("RPG ASC appears in the Add Component picker"), PickerEntries && PickerEntries->ContainsByPredicate(
			[ComponentClass](const FComponentClassComboEntryPtr& Entry)
			{
				return Entry->GetComponentClass().Get() == ComponentClass && Entry->IsIncludedInFilter();
			}));
	}));

	const FString Name = TEXT("AbilitySystemActor_") + FGuid::NewGuid().ToString(EGuidFormats::Digits);
	UPackage* Package = CreatePackage(*(TEXT("/Temp/") + Name));
	Package->SetFlags(RF_Transient);
	TStrongObjectPtr<UBlueprint> Blueprint(FKismetEditorUtilities::CreateBlueprint(AActor::StaticClass(), Package,
		FName(*Name), BPTYPE_Normal, UBlueprint::StaticClass(), UBlueprintGeneratedClass::StaticClass()));
	if (!TestNotNull(TEXT("A plain Actor Blueprint can be created"), Blueprint.Get())) { return false; }

	USimpleConstructionScript* ConstructionScript = Blueprint->SimpleConstructionScript;
	ConstructionScript->AddNode(ConstructionScript->CreateNode(ComponentClass, TEXT("RPGAbilitySystem")));
	FKismetEditorUtilities::CompileBlueprint(Blueprint.Get());
	if (!TestTrue(TEXT("The Actor Blueprint with an RPG ASC compiles"), Blueprint->Status != BS_Error)) { return false; }

	const auto Values = UWorld::InitializationValues().AllowAudioPlayback(false).CreatePhysicsScene(false)
		.CreateNavigation(false).CreateAISystem(false).ShouldSimulatePhysics(false).CreateFXSystem(false);
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false, NAME_None, nullptr, true, ERHIFeatureLevel::Num, &Values);
	GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
	World->InitializeActorsForPlay(FURL());
	AActor* Actor = World->SpawnActor<AActor>(Blueprint->GeneratedClass.Get());
	if (TestNotNull(TEXT("The plain Actor Blueprint can spawn"), Actor))
	{
		auto* ASC = Actor->FindComponentByClass<URPGAbilitySystemComponent>();
		if (TestNotNull(TEXT("The added component exists at runtime"), ASC))
		{
			TestEqual(TEXT("GAS finds the attached component"), UAbilitySystemBlueprintLibrary::GetAbilitySystemComponent(Actor),
				static_cast<UAbilitySystemComponent*>(ASC));
			TestEqual(TEXT("GAS initializes the owning actor"), ASC->GetOwnerActor(), Actor);
			TestEqual(TEXT("GAS initializes the avatar"), ASC->GetAvatarActor(), Actor);
			TestNull(TEXT("A plain actor has no character owner"), ASC->GetBaseCharacterOwner());

			const FGameplayAbilitySpecHandle Handle = ASC->GiveAbility(FGameplayAbilitySpec(UGameplayAbility::StaticClass()));
			TestTrue(TEXT("A plain actor can receive a standard GAS ability"), Handle.IsValid());
			TestTrue(TEXT("The standard GAS ability can instantiate and activate"), ASC->TryActivateAbility(Handle));
			ASC->ClearAbility(Handle);

			// The existing jump asset has no Allowed Characters restriction. Only grant it here.
			const FRPGId AbilityId(FName(TEXT("a1000")));
			const TSharedRef<int32> LearnedCount = MakeShared<int32>(INDEX_NONE);
			ASC->LearnAbilities({ FAbilityData(AbilityId, 1) }, [LearnedCount](const TArray<FAbilityData>& Learned)
			{
				*LearnedCount = Learned.Num();
			});
			const double Timeout = FPlatformTime::Seconds() + 10.0;
			ADD_LATENT_AUTOMATION_COMMAND(FFunctionLatentCommand([this, World, WeakASC = MakeWeakObjectPtr(ASC), AbilityId, LearnedCount, Timeout]()
			{
				if (*LearnedCount == INDEX_NONE && FPlatformTime::Seconds() < Timeout) { return false; }
				TestEqual(TEXT("The unrestricted RPG ability loads and grants on a plain actor"), *LearnedCount, 1);
				TestTrue(TEXT("The learned ability has a valid spec"), WeakASC.IsValid() && WeakASC->HasLearnedAbility(AbilityId));
				World->DestroyWorld(false);
				GEngine->DestroyWorldContext(World);
				return true;
			}));
			return true;
		}
	}
	World->DestroyWorld(false);
	GEngine->DestroyWorldContext(World);
	return true;
}
#endif
