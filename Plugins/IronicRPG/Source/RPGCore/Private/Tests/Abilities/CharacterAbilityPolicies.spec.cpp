// Copyright Ironic Studio. All Rights Reserved.
#if WITH_DEV_AUTOMATION_TESTS && WITH_EDITOR
#include "Abilities/AbilityAsset.h"
#include "Abilities/RPGGameplayAbility.h"
#include "Animation/AnimInstance.h"
#include "Components/SkeletalMeshComponent.h"
#include "Characters/BaseCharacter.h"
#include "Characters/CharacterAsset.h"
#include "Characters/Components/CharacterAbilitySystemComponent.h"
#include "Controllers/RPGPlayerController.h"
#include "Engine/AssetManager.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "HAL/IConsoleManager.h"
#include "Misc/AutomationTest.h"
#include "UObject/StrongObjectPtr.h"
#include "UObject/UnrealType.h"

namespace AbilityPoliciesRoundTrip
{
	struct FState
	{
		TStrongObjectPtr<UGameInstance> GameInstance;
		UWorld* World = nullptr;
		ABaseCharacter* Character = nullptr;
		ARPGPlayerController* Controller = nullptr;
		UCharacterAsset* Asset = nullptr;
		URPGAbilitySystemComponent* ASC = nullptr;
		FGameplayTag Input;
		FRPGId AttackId;
		FCharacterSaveData Snapshot;
		FRPGId InnateId = FRPGId(FName(TEXT("a0001")));
		int32 Stage = 0;
		int32 Frames = 0;
		int32 Activated = 0;
		FDelegateHandle ActivatedHandle;
		int32 OriginalDelay = 1;
	public:
		void SettleInputAndAnimation(FAutomationTestBase* Test)
		{
			ASC->AbilityInputTagReleased(Input);
			ASC->CancelAllAbilities();
			if (auto* Animation = Character->GetMesh()->GetAnimInstance())
			{
				// This fixture does not tick its standalone World; retire blend-out before structural appearance initialization.
				Animation->Montage_Stop(0.f);
				for (int32 Frame = 0; Frame < 10 && Animation->IsAnyMontagePlaying(); ++Frame) { Animation->TickMontageOnly(1.f / 60.f); }
				Test->TestFalse(TEXT("Round-trip initialization starts at a safe animation point"), Animation->IsAnyMontagePlaying());
			}
		}
		~FState()
		{
			if (ASC) { ASC->AbilityActivatedCallbacks.Remove(ActivatedHandle); ASC->CancelAllAbilities(); }
			if (Controller) { Controller->UnPossess(); }
			if (GameInstance.IsValid()) { GameInstance->Shutdown(); }
			if (World) { World->DestroyWorld(false); GEngine->DestroyWorldContext(World); }
			IConsoleManager::Get().FindConsoleVariable(TEXT("s.StreamableDelegateDelayFrames"))->Set(OriginalDelay, ECVF_SetByCode);
		}
	};
}

DEFINE_LATENT_AUTOMATION_COMMAND_TWO_PARAMETER(FCheckAbilityPoliciesRoundTrip,
	TSharedPtr<AbilityPoliciesRoundTrip::FState>, State, FAutomationTestBase*, Test);
bool FCheckAbilityPoliciesRoundTrip::Update()
{
	if (++State->Frames > 300)
	{
		Test->AddError(FString::Printf(TEXT("Initialization timed out at policy stage %d"), State->Stage));
		return true;
	}
	if (!State->Character->IsCharacterDataInitialized()) { return false; }
	FAbilityData Innate;
	Test->TestTrue(TEXT("Innate grant exists after every initialization"), State->ASC->FindAbilityDataById(State->InnateId, Innate));
	Test->TestFalse(TEXT("Innate grant never saves"), Innate.bSaveToCharacterData);
	Test->TestEqual(TEXT("Innate level comes from definition"), Innate.Level, 3);
	Test->TestFalse(TEXT("Innate grant cannot upgrade"), State->ASC->SetAbilityLevelById(State->InnateId, 8));
	State->ASC->UnlearnAbility(State->InnateId);
	Test->TestTrue(TEXT("Innate grant cannot be forgotten"), State->ASC->HasLearnedAbility(State->InnateId));
	FAbilityData Attack;
	const bool bLearned = State->ASC->FindAbilityDataById(State->AttackId, Attack);
	if (State->Stage == 3 && !bLearned) { return false; }
	if (State->Stage == 0)
	{
		Test->TestTrue(TEXT("Actual default character learns its equipped attack"), bLearned);
		if (!bLearned) { return true; }
		Test->TestTrue(TEXT("Initial learned skills are always saveable"), Attack.bSaveToCharacterData);
		Test->TestTrue(TEXT("Mutable skill can upgrade"), State->ASC->SetAbilityLevelById(State->AttackId, 4));
		Test->TestEqual(TEXT("Upgrade immediately updates the GAS spec"),
			State->ASC->FindAbilitySpecFromHandle(Attack.AbilitySpecHandle)->Level, 4);
		Test->AddInfo(FString::Printf(TEXT("Before: id=%s learned=1 save=%d equippable=%d"),
			*State->AttackId.ToString(), Attack.bSaveToCharacterData, Attack.AbilityAsset->GetbCanBeEquipped()));
		State->ASC->AbilityInputTagPressed(State->Input);
		Test->TestTrue(TEXT("Actual light-attack input activates GAS before the data round trip"), State->Activated > 0);
		if (State->Activated == 0) { return true; }
		State->SettleInputAndAnimation(Test);
		State->Snapshot = State->Character->GetCharacterData();
		const bool bInSnapshot = State->Snapshot.LearnedAbilities.ContainsByPredicate([&](const FAbilityData& Data)
			{ return Data.AbilityId == State->AttackId; });
		Test->AddInfo(FString::Printf(TEXT("Snapshot: attack learned record=%d; input mapping=%s"),
			bInSnapshot, *State->Snapshot.EquippedAbilities.FindRef(State->Input).ToString()));
		Test->TestTrue(TEXT("Snapshot retains the learned attack"), bInSnapshot);
		Test->TestFalse(TEXT("Snapshot excludes innate grants"), State->Snapshot.LearnedAbilities.ContainsByPredicate(
			[&](const FAbilityData& Data) { return Data.AbilityId == State->InnateId; }));
		// Old saves may contain innate records; definitions still own their level and policy.
		State->Snapshot.LearnedAbilities.Add(FAbilityData(State->InnateId, 99, true));
		State->Snapshot.bIsSaveData = true;
		State->Activated = 0;
		State->Stage = 1;
		State->Frames = 0;
		State->Character->InitCharacterData(State->Asset, State->Snapshot);
		return false;
	}
	if (State->Stage == 1)
	{
		State->ASC->AbilityInputTagPressed(State->Input);
		Test->AddInfo(FString::Printf(TEXT("After: learned=%d equippable=%d activation count=%d"),
			bLearned, State->ASC->CanEquipAbilityById(State->AttackId), State->Activated));
		Test->TestTrue(TEXT("Light-attack input must still activate GAS after character-data round trip"), State->Activated > 0);
		Test->TestEqual(TEXT("Upgraded level survives round trip"), Attack.Level, 4);
		State->SettleInputAndAnimation(Test);
		State->ASC->UnlearnAbility(State->AttackId);
		FCharacterSaveData Control = State->Character->GetCharacterData();
		Test->TestFalse(TEXT("Removing a skill clears its input slot"), Control.EquippedAbilities.Contains(State->Input));
		State->Activated = 0;
		State->Stage = 2;
		State->Frames = 0;
		State->Character->InitCharacterData(State->Asset, Control);
		return false;
	}
	if (State->Stage == 2)
	{
		Test->TestFalse(TEXT("Loading does not resurrect a forgotten initial skill"), bLearned);
		State->ASC->UnlearnAllAbilities();
		Test->TestTrue(TEXT("Bulk unlearn retains innate grants"), State->ASC->HasLearnedAbility(State->InnateId));
		State->Stage = 3;
		State->Frames = 0;
		State->ASC->LearnAbility(FAbilityData(State->AttackId, 2, false));
		return false;
	}
	Test->TestTrue(TEXT("Newly learned mutable skill ignores false save flag"), Attack.bSaveToCharacterData);
	Test->TestFalse(TEXT("Mutable levels must stay positive"), State->ASC->SetAbilityLevelById(State->AttackId, 0));
	State->ASC->UnlearnAllAbilities();
	Test->TestFalse(TEXT("Bulk unlearn removes mutable skills"), State->ASC->HasLearnedAbility(State->AttackId));
	Test->TestTrue(TEXT("Bulk unlearn still retains innate grants"), State->ASC->HasLearnedAbility(State->InnateId));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAbilityPoliciesRoundTripTest, "IronicRPG.RPGCore.AbilityPolicies.RealCharacterRoundTrip",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAbilityPoliciesRoundTripTest::RunTest(const FString& Parameters)
{
	auto State = MakeShared<AbilityPoliciesRoundTrip::FState>();
	auto* Delay = IConsoleManager::Get().FindConsoleVariable(TEXT("s.StreamableDelegateDelayFrames"));
	State->OriginalDelay = Delay->GetInt();
	// Nested cold bundle loads require the engine's normal deferred completion callbacks.
	Delay->Set(1, ECVF_SetByCode);
	State->GameInstance.Reset(NewObject<UGameInstance>(GEngine));
	State->GameInstance->InitializeStandalone(FName(*FGuid::NewGuid().ToString()));
	State->World = State->GameInstance->GetWorld();
	State->World->InitializeActorsForPlay(FURL());
	State->Asset = LoadObject<UCharacterAsset>(nullptr, TEXT("/Game/DataAssets/Character/DA_Atom.DA_Atom"));
	UClass* Class = LoadClass<ABaseCharacter>(nullptr, TEXT("/Game/Characters/BP_PlayableCharacter.BP_PlayableCharacter_C"));
	if (!TestNotNull(TEXT("Current character asset loads"), State->Asset) || !TestNotNull(TEXT("Current playable BP loads"), Class)) { return false; }
	if (auto Handle = UAssetManager::Get().LoadPrimaryAsset(State->Asset->GetPrimaryAssetId(), { "Character", "UI" }))
		{ Handle->WaitUntilComplete(); }
	State->Asset = DuplicateObject<UCharacterAsset>(State->Asset, State->GameInstance.Get());
	auto* InnateProperty = FindFProperty<FArrayProperty>(UCharacterAsset::StaticClass(), TEXT("InnateAbilities"));
	*InnateProperty->ContainerPtrToValuePtr<TArray<FAbilityData>>(State->Asset) = { FAbilityData(State->InnateId, 3, true) };
	State->Input = FGameplayTag::RequestGameplayTag(TEXT("Input.NormalAttack"));
	State->AttackId = State->Asset->GetDefaultData().EquippedAbilities.FindRef(State->Input);
	if (!TestTrue(TEXT("Current default asset maps the light attack input"), State->AttackId.IsValid())) { return false; }
	State->Character = State->World->SpawnActorDeferred<ABaseCharacter>(Class, FTransform::Identity);
	State->Character->AutoPossessAI = EAutoPossessAI::Disabled;
	State->Character->AIControllerClass = nullptr;
	State->Character->FinishSpawning(FTransform::Identity);
	State->Controller = State->World->SpawnActor<ARPGPlayerController>();
	State->Controller->SetAsLocalPlayerController();
	State->Controller->Possess(State->Character);
	State->ASC = State->Character->AbilitySystemComponent;
	State->ASC->InitAbilityActorInfo(State->Character, State->Character);
	State->ActivatedHandle = State->ASC->AbilityActivatedCallbacks.AddLambda([WeakState = TWeakPtr<AbilityPoliciesRoundTrip::FState>(State)](UGameplayAbility* Ability)
	{
		if (auto S = WeakState.Pin())
			if (const auto* RPG = Cast<URPGGameplayAbility>(Ability))
				if (RPG->GetAbilityAsset() && RPG->GetAbilityAsset()->GetId() == S->AttackId) { ++S->Activated; }
	});
	State->Character->InitCharacterDataDefault(State->Asset);
	ADD_LATENT_AUTOMATION_COMMAND(FCheckAbilityPoliciesRoundTrip(State, this));
	return true;
}
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FAbilityDefinitionPolicies, "IronicRPG.RPGCore.AbilityPolicies.DefinitionValidation",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FAbilityDefinitionPolicies::RunTest(const FString& Parameters)
{
	auto* Asset = NewObject<UCharacterAsset>();
	const FProperty* Legacy = FindFProperty<FProperty>(ABaseCharacter::StaticClass(), TEXT("DefaultAbilities"));
	TestFalse(TEXT("Hidden legacy grants still serialize when Blueprints are saved"), Legacy->HasAnyPropertyFlags(CPF_Deprecated));
	TestFalse(TEXT("Legacy grants are no longer editable authoring"), Legacy->HasAnyPropertyFlags(CPF_Edit));
	auto* DefaultProperty = FindFProperty<FStructProperty>(UCharacterAsset::StaticClass(), TEXT("DefaultData"));
	auto& Defaults = *DefaultProperty->ContainerPtrToValuePtr<FCharacterSaveData>(Asset);
	auto* InnateProperty = FindFProperty<FArrayProperty>(UCharacterAsset::StaticClass(), TEXT("InnateAbilities"));
	auto& Innates = *InnateProperty->ContainerPtrToValuePtr<TArray<FAbilityData>>(Asset);
	const FRPGId LearnedId(FName(TEXT("a980001"))), InnateId(FName(TEXT("a980002")));
	Defaults.LearnedAbilities.Add(FAbilityData(LearnedId, 2, false));
	Innates.Add(FAbilityData(InnateId, 3, true));
	FString Error;
	TestTrue(TEXT("Different skill sources validate"), Asset->ValidateAbilityDefinitions(Error));
	TestTrue(TEXT("Initial learned policy is forced on runtime copies"), Asset->GetDefaultData().LearnedAbilities[0].bSaveToCharacterData);
	TestFalse(TEXT("Innate policy is forced on runtime copies"), Asset->GetInnateAbilities()[0].bSaveToCharacterData);
	FPropertyChangedEvent Changed(DefaultProperty);
	static_cast<UObject*>(Asset)->PostEditChangeProperty(Changed);
	TestTrue(TEXT("Editor forces learned save policy"), Defaults.LearnedAbilities[0].bSaveToCharacterData);
	TestFalse(TEXT("Editor forces innate save policy"), Innates[0].bSaveToCharacterData);
	TestTrue(TEXT("Initial save checkbox is locked"), Defaults.LearnedAbilities[0].bSavePolicyLock);
	TestTrue(TEXT("Innate save checkbox is locked"), Innates[0].bSavePolicyLock);
	Innates.Add(FAbilityData(LearnedId, 1, false));
	TestFalse(TEXT("Cross-list duplicate is invalid"), Asset->ValidateAbilityDefinitions(Error));
	Innates.Pop();
	const FAbilityData Duplicate = Defaults.LearnedAbilities[0];
	Defaults.LearnedAbilities.Add(Duplicate);
	TestFalse(TEXT("Duplicate within initial list is invalid"), Asset->ValidateAbilityDefinitions(Error));
	Defaults.LearnedAbilities.Pop();
	Innates[0].Level = 0;
	TestFalse(TEXT("Nonpositive innate level is invalid"), Asset->ValidateAbilityDefinitions(Error));
	Innates[0].Level = 1;
	Innates[0].AbilityId = FRPGId();
	TestFalse(TEXT("Empty innate Id is invalid"), Asset->ValidateAbilityDefinitions(Error));
	return true;
}
#endif
