// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "DialogueTrigger.h"
#include "Tests/NarrativeRuntimeTestTypes.h"
#include "Characters/CharacterAsset.h"
#include "Characters/BaseCharacter.h"
#include "Engine/GameInstance.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "Misc/AutomationTest.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

namespace SceneSpawnTests
{
	struct FState
	{
		TStrongObjectPtr<UGameInstance> Game{NewObject<UGameInstance>(GEngine)};
		TStrongObjectPtr<UCharacterAsset> Asset;
		TArray<FAbilityData> PreviousAbilities;
		TSoftObjectPtr<UChooserTable> PreviousAnimation;
		UWorld* World = nullptr;
		ADialogueTrigger* Trigger = nullptr;
		APlayerController* Player = nullptr;
		FGuid Speaker = FGuid::NewGuid();
		bool bDone = false;
		bool bSuccess = false;
		double Started = FPlatformTime::Seconds();
		FState()
		{
			Game->InitializeStandalone(FName(*FGuid::NewGuid().ToString()));
			World = Game->GetWorld();
			World->InitializeActorsForPlay(FURL());
			World->BeginPlay();
			World->SetBegunPlay(true);
			Player = World->SpawnActor<APlayerController>(); Player->SetAsLocalPlayerController();
			Trigger = World->SpawnActor<ADialogueTrigger>();
			Trigger->DialogueClass = UNarrativeRuntimeTestDialogue::StaticClass();
			auto& Binding = Trigger->SpeakerBindings.AddDefaulted_GetRef();
			Binding.SpeakerGuid = Speaker;
			Binding.MissingSceneActor = EDialogueSceneMissingPolicy::SpawnIfMissing;
			Asset.Reset(LoadObject<UCharacterAsset>(nullptr, TEXT("/Game/DataAssets/Character/DA_TestEnemy.DA_TestEnemy")));
			if (Asset)
			{
				// Isolate scene lifetime orchestration from production ability and animation bundle timing.
				PreviousAbilities = *FindFProperty<FArrayProperty>(UCharacterAsset::StaticClass(), TEXT("InnateAbilities"))->
					ContainerPtrToValuePtr<TArray<FAbilityData>>(Asset.Get());
				PreviousAnimation = Asset->GetAnimationTable();
				FindFProperty<FArrayProperty>(UCharacterAsset::StaticClass(), TEXT("InnateAbilities"))->
					ContainerPtrToValuePtr<TArray<FAbilityData>>(Asset.Get())->Reset();
				FindFProperty<FSoftObjectProperty>(UCharacterAsset::StaticClass(), TEXT("AnimationTable"))->SetObjectPropertyValue_InContainer(Asset.Get(), nullptr);
				Binding.SpawnCharacterId = Asset->GetId();
			}
			Binding.SpawnCharacterClass = ABaseCharacter::StaticClass();
		}
		~FState()
		{
			Game->Shutdown(); World->SetBegunPlay(false); World->DestroyWorld(false); GEngine->DestroyWorldContext(World);
			if (Asset)
			{
				*FindFProperty<FArrayProperty>(UCharacterAsset::StaticClass(), TEXT("InnateAbilities"))->
					ContainerPtrToValuePtr<TArray<FAbilityData>>(Asset.Get()) = PreviousAbilities;
				*FindFProperty<FSoftObjectProperty>(UCharacterAsset::StaticClass(), TEXT("AnimationTable"))->
					ContainerPtrToValuePtr<TSoftObjectPtr<UChooserTable>>(Asset.Get()) = PreviousAnimation;
			}
		}
	};
}
DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FVerifySceneSpawn, FAutomationTestBase*, Test, TSharedPtr<SceneSpawnTests::FState>, State);
bool FVerifySceneSpawn::Update()
{
	State->World->Tick(LEVELTICK_All, 0.1f);
	if (!State->bDone && FPlatformTime::Seconds() - State->Started < 30.) { return false; }
	if (!Test->TestTrue(TEXT("Formal character preparation succeeds"), State->bDone && State->bSuccess)) { return true; }
	auto* Actor = State->Trigger->GetBoundSpeakerActor(State->Speaker, State->Player);
	if (!Test->TestNotNull(TEXT("The generated character is registered on its Trigger"), Actor)) { return true; }
	Test->TestNotNull(TEXT("The formal result is a BaseCharacter"), Cast<ABaseCharacter>(Actor));
	auto Reused = MakeShared<bool>(false);
	State->Trigger->PrepareDialogueParty(State->Player, [Reused](bool bReady) { *Reused = bReady; });
	Test->TestTrue(TEXT("Second preparation reuses the ready instance synchronously"), *Reused);
	Test->TestEqual(TEXT("The same Speaker keeps exactly the same Actor"), State->Trigger->GetBoundSpeakerActor(State->Speaker), Actor);
	Actor->Destroy();
	auto LostRejected = MakeShared<bool>(false);
	State->Trigger->PrepareDialogueParty(State->Player, [LostRejected](bool bReady) { *LostRejected = !bReady; });
	Test->TestTrue(TEXT("A lost generated actor is not silently respawned"), *LostRejected);
	Test->TestNull(TEXT("No replacement was generated"), State->Trigger->GetBoundSpeakerActor(State->Speaker));
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FSceneSpawnTest, "IronicRPG.Narrative.SceneSpawn.ReuseAndLostActor",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FSceneSpawnTest::RunTest(const FString&)
{
	auto State = MakeShared<SceneSpawnTests::FState>();
	TWeakPtr<SceneSpawnTests::FState> Weak(State);
	State->Trigger->PrepareDialogueParty(State->Player, [Weak](bool bSuccess)
	{ if (auto Current = Weak.Pin()) { Current->bSuccess = bSuccess; Current->bDone = true; } });
	ADD_LATENT_AUTOMATION_COMMAND(FVerifySceneSpawn(this, State));
	return true;
}
#endif
